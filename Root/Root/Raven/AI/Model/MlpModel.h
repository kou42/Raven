#pragma once

#include "Raven/AI/Model/Activation.h"
#include "Raven/AI/Model/Parameter.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace Raven::ai
{
// 全結合層を重ねたモデルの構成です。出力層には活性化関数を適用しません。
struct MlpConfig
{
    static constexpr std::size_t s_MaxWidth = 4096;
    static constexpr std::size_t s_MaxHiddenLayers = 8;

    std::size_t m_InputDimension = 0;
    std::vector<std::size_t> m_HiddenDimensions;
    std::size_t m_OutputDimension = 0;
    Activation m_HiddenActivation = Activation::ReLU;

    [[nodiscard]] AiStatus Validate() const;
    [[nodiscard]] std::size_t GetLayerCount() const;
    // layer番目の層の重みの形状[出力, 入力]です。
    [[nodiscard]] TensorShape GetWeightShape(std::size_t layer) const;

    bool operator==(const MlpConfig&) const = default;
};

// 推論に必要な値だけの、変更しないコピーです。勾配とOptimizerの状態は含みません。
// 学習中のモデルとは領域を共有しないため、学習を続けながら別のthreadで推論に使えます。
struct MlpWeights
{
    struct Layer
    {
        BatchMatrix<double> m_Weight;
        BatchMatrix<double> m_Bias;
    };

    MlpConfig m_Config;
    std::vector<Layer> m_Layers;

    // 構成と各行列の形状が一致し、すべての値が有限ならSuccessです。
    [[nodiscard]] AiStatus Validate() const;
};

// 推論の作業領域です。呼び出し側がagentまたはthreadごとに所有し、同時に共有しません。
struct MlpInferenceScratch
{
    std::vector<BatchMatrix<double>> m_LayerOutputs;
};

// input[B, 入力次元]からoutput[B, 出力次元]を計算します。失敗した場合はoutputを変更しません。
[[nodiscard]] AiStatus EvaluateMlp(const MlpWeights& weights, ConstMatrixView<double> input, MlpInferenceScratch& scratch,
    BatchMatrix<double>& output);

// 学習用のモデルです。重み、勾配、順伝播の途中結果を所有します。1つのthreadだけから使います。
class MlpModel
{
public:
    // Forwardの結果とBackwardの対応を確認する値です。
    struct ForwardToken
    {
        std::uint64_t m_Generation = 0;
        std::size_t m_BatchSize = 0;
    };

    // seedから決まる初期値でモデルを作ります。失敗した場合はnulloptで、理由をstatusへ書き込みます。
    [[nodiscard]] static std::optional<MlpModel> Create(const MlpConfig& config, std::uint64_t seed, AiStatus& status);

    // 途中結果を保持して順伝播します。outputは次のForwardまで有効です。
    [[nodiscard]] AiStatus Forward(ConstMatrixView<double> input, ForwardToken& token);
    [[nodiscard]] ConstMatrixView<double> GetOutput() const;

    // 出力に関する損失の勾配から、全パラメータの勾配を計算して加算します。
    // Forwardをやり直した後や重みを変更した後の古いtokenはStaleCacheとして拒否します。
    // 失敗した場合、パラメータの勾配は変更しません。
    [[nodiscard]] AiStatus Backward(const ForwardToken& token, ConstMatrixView<double> outputGradient);

    void ZeroGradients();

    [[nodiscard]] const MlpConfig& GetConfig() const;
    [[nodiscard]] std::span<const Parameter> GetParameters() const;
    // 重みを変更するための参照です。取得した時点で、保持している順伝播の結果を無効にします。
    [[nodiscard]] std::span<Parameter> GetMutableParameters();

    [[nodiscard]] std::shared_ptr<const MlpWeights> CreateSnapshot() const;
    // 構成が同じスナップショットの重みへ戻します。
    [[nodiscard]] AiStatus Restore(const MlpWeights& weights);

private:
    MlpModel() = default;

    MlpConfig m_Config;
    // 層ごとに、重み、バイアスの順で並びます。
    std::vector<Parameter> m_Parameters;
    // 先頭は入力のコピー、以降は各層の活性化後の出力です。
    std::vector<BatchMatrix<double>> m_Activations;
    std::vector<BatchMatrix<double>> m_NewGradients;
    std::uint64_t m_Generation = 0;
    bool m_HasForward = false;
};
}
