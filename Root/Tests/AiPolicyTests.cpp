#include "AiTestSupport.h"
#include "Raven/AI/Evaluation/PolicyEvaluator.h"
#include "Raven/AI/Learning/Trainer.h"
#include "Raven/AI/Policy/MlpPolicy.h"
#include "Raven/AI/Policy/ReplayPolicy.h"
#include "Raven/AI/Policy/RulePolicy.h"
#include "Raven/Math/Random/RandomDistribution.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <limits>
#include <numbers>

namespace
{
namespace Ai = Raven::ai;
namespace Experiment = Raven::experiment;
namespace Math = Raven::math;
using AiTest::Check;
using AiTest::CheckStatus;
using AiTest::Near;
using AiStatus = Ai::AiStatus;
using ExperimentStatus = Experiment::ExperimentStatus;
using Matrix = Ai::BatchMatrix<double>;

static_assert(Ai::Policy<Ai::RulePolicy> && Ai::Policy<Ai::MlpPolicy> && Ai::Policy<Ai::ReplayPolicy>);

// 学習データの行動の平均を常に返す、比較用の方策です。
struct MeanPolicy
{
    Experiment::Action m_Action;

    Ai::PolicyResult Evaluate(const Experiment::Observation&) const
    {
        return { m_Action, ExperimentStatus::Success };
    }
};

void TestSchema()
{
    const auto schema = Ai::CreateTrackingPolicySchema();
    Check(schema.Validate() == ExperimentStatus::Success, "tracking schema");
    Check(schema.GetObservationDimension() == 4 && schema.GetActionDimension() == 3 && schema.GetContinuousDimension() == 2, "dimensions");
    auto invalid = schema;
    invalid.m_ActionKinds.pop_back();
    Check(invalid.Validate() == ExperimentStatus::InvalidInput, "kind count");
    invalid = schema;
    invalid.m_Schema.m_Actions[1].m_Maximum = 2.0;
    Check(invalid.Validate() == ExperimentStatus::InvalidInput, "binary range");
    invalid = schema;
    std::swap(invalid.m_Schema.m_Actions[0], invalid.m_Schema.m_Actions[1]);
    std::swap(invalid.m_ActionKinds[0], invalid.m_ActionKinds[1]);
    Check(invalid.Validate() == ExperimentStatus::InvalidInput, "binary before continuous");
    invalid = schema;
    invalid.m_Schema.m_Actions[0].m_Minimum = 0.5;
    Check(invalid.Validate() == ExperimentStatus::InvalidInput, "unit vector without zero");
    invalid = schema;
    invalid.m_Schema.m_Version = 2;
    Check(invalid.Validate() == ExperimentStatus::Unsupported, "schema version");
}

void TestActionValidator()
{
    const auto schema = Ai::CreateTrackingPolicySchema();
    auto result = Ai::ValidateAction(schema, { { 0.6, -0.8, 1.0 } });
    Check(result.m_Status == ExperimentStatus::Success && result.m_WasLimited == false && result.m_Applied == result.m_Requested, "valid action");
    result = Ai::ValidateAction(schema, { { 1.0, 1.0, 0.0 } });
    Check(result.m_Status == ExperimentStatus::Success && result.m_WasLimited, "diagonal is limited");
    Check(Near(result.m_Applied.m_Values[0], std::numbers::sqrt2 / 2, 1e-15), "diagonal length");
    Check(result.m_Requested.m_Values[0] == 1.0, "requested is kept");
    result = Ai::ValidateAction(schema, { { -5.0, 0.0, 0.0 } });
    Check(result.m_WasLimited && result.m_Applied.m_Values[0] == -1.0, "bounds");
    Check(result.m_Applied.Validate(schema.m_Schema) == ExperimentStatus::Success, "applied fits schema");

    const Experiment::Action neutral{ { 0.0, 0.0, 0.0 } };
    result = Ai::ValidateAction(schema, { { 1.0, 0.0 } });
    Check(result.m_Status == ExperimentStatus::InvalidInput && result.m_Applied == neutral, "action size");
    result = Ai::ValidateAction(schema, { { 1.0, std::nan(""), 0.0 } });
    Check(result.m_Status == ExperimentStatus::NumericalFailure && result.m_Applied == neutral, "nonfinite action");
    result = Ai::ValidateAction(schema, { { 1.0, 0.0, 0.5 } });
    Check(result.m_Status == ExperimentStatus::InvalidInput && result.m_Applied == neutral, "fractional binary");
    result = Ai::ValidateAction({}, neutral);
    Check(result.m_Status != ExperimentStatus::Success, "invalid schema");
}

void TestRuleAndReplay()
{
    Ai::RulePolicy rule;
    auto result = rule.Evaluate({ { 3.0, 4.0, 0.0, 0.0 }, {} });
    Check(result.m_Status == ExperimentStatus::Success && Near(result.m_Action.m_Values[0], 0.6, 1e-15)
        && Near(result.m_Action.m_Values[1], 0.8, 1e-15) && result.m_Action.m_Values[2] == 1.0, "run to far goal");
    result = rule.Evaluate({ { 0.5, 0.0, 1.0, 0.0 }, {} });
    Check(Near(result.m_Action.m_Values[0], 0.25, 1e-15) && result.m_Action.m_Values[2] == 0.0, "slow near goal");
    result = rule.Evaluate({ { 0.1, 0.1, 5.0, 0.0 }, {} });
    Check(result.m_Action.m_Values == std::vector<double>{ 0.0, 0.0, 0.0 }, "stop at goal");
    Check(rule.Evaluate({ { 1.0, 2.0 }, {} }).m_Status == ExperimentStatus::InvalidInput, "observation size");
    Check(rule.Evaluate({ { 1.0, 2.0, 0.0, 0.0 }, { false, true, false, false } }).m_Status == ExperimentStatus::Partial, "missing observation");
    Check(rule.Evaluate({ { std::nan(""), 2.0, 0.0, 0.0 }, {} }).m_Status == ExperimentStatus::NumericalFailure, "nonfinite observation");
    Ai::RulePolicy invalid(Ai::TrackingRuleConfig{ -1.0 });
    Check(invalid.Evaluate({ { 1.0, 2.0, 0.0, 0.0 }, {} }).m_Status == ExperimentStatus::InvalidInput, "rule config");

    Ai::ReplayPolicy replay({ { { 1.0 } }, { { 2.0 } } });
    Check(replay.Evaluate({}).m_Action.m_Values[0] == 1.0 && replay.Evaluate({}).m_Action.m_Values[0] == 2.0, "replay order");
    Check(replay.Evaluate({}).m_Status == ExperimentStatus::LimitReached, "replay end");
    replay.Reset();
    Check(replay.Evaluate({}).m_Action.m_Values[0] == 1.0, "replay reset");
}

// 範囲のない観測から、左・停止・右の3択と、上下の2択を同時に決める課題です。連続値とBinaryも含めます。
Ai::PolicySchema CreateChoiceSchema()
{
    Ai::PolicySchema schema;
    Experiment::FeatureSpec position{ "position", "m", "world", 2 };
    position.m_IsBounded = false;
    schema.m_Schema.m_Version = Experiment::ExperimentSchema::s_UnboundedVersion;
    schema.m_Schema.m_Features = { position };
    schema.m_Schema.m_Actions = {
        { { "speed", "1", "self", 1, Experiment::DType::Float64, -1, 1 } },
        { { "jump", "1", "self", 1, Experiment::DType::Float64, 0, 1 } },
        { { "horizontal", "1", "world", 1, Experiment::DType::Float64, 0, 2 } },
        { { "vertical", "1", "world", 1, Experiment::DType::Float64, 0, 1 } } };
    schema.m_ActionKinds = { Ai::ActionKind::Continuous, Ai::ActionKind::Binary, Ai::ActionKind::Categorical, Ai::ActionKind::Categorical };
    // 3択は0=左、1=停止、2=右なので、中立は1番です。
    schema.m_NeutralCategories = { 1, 0 };
    return schema;
}

void TestCategoricalSchema()
{
    const auto schema = CreateChoiceSchema();
    Check(schema.Validate() == ExperimentStatus::Success, "choice schema");
    Check(schema.GetActionDimension() == 4 && schema.GetContinuousDimension() == 1 && schema.GetBinaryDimension() == 1
        && schema.GetModelOutputDimension() == 7 && schema.GetCategoryCounts() == std::vector<std::size_t>{ 3, 2 }, "choice dimensions");
    auto repeated = schema;
    repeated.m_Schema.m_Actions[2].m_Dimension = 2;
    Check(repeated.Validate() == ExperimentStatus::InvalidInput, "neutral per component");
    repeated.m_NeutralCategories = { 1, 1, 0 };
    Check(repeated.Validate() == ExperimentStatus::Success && repeated.GetModelOutputDimension() == 10, "repeated choice");
    auto invalid = schema;
    invalid.m_NeutralCategories = {};
    Check(invalid.Validate() == ExperimentStatus::InvalidInput, "missing neutral");
    invalid = schema;
    invalid.m_NeutralCategories[1] = 2;
    Check(invalid.Validate() == ExperimentStatus::InvalidInput, "neutral range");
    for (const double maximum : { 0.0, 1.5 })
    {
        invalid = schema;
        invalid.m_Schema.m_Actions[2].m_Maximum = maximum;
        Check(invalid.Validate() == ExperimentStatus::InvalidInput, "category count");
    }
    invalid.m_Schema.m_Actions[2].m_Maximum = 1024.0;
    Check(invalid.Validate() == ExperimentStatus::LimitReached, "category limit");
    for (const std::size_t other : { std::size_t(0), std::size_t(1) })
    {
        invalid = schema;
        std::swap(invalid.m_Schema.m_Actions[other], invalid.m_Schema.m_Actions[2]);
        std::swap(invalid.m_ActionKinds[other], invalid.m_ActionKinds[2]);
        Check(invalid.Validate() == ExperimentStatus::InvalidInput, "categorical order");
    }

    auto result = Ai::ValidateAction(schema, { { 2.0, 1.0, 2.0, 1.0 } });
    Check(result.m_Status == ExperimentStatus::Success && result.m_Applied.m_Values == std::vector<double>{ 1.0, 1.0, 2.0, 1.0 }, "valid choice");
    const Experiment::Action neutral{ { 0.0, 0.0, 1.0, 0.0 } };
    for (const double value : { -1.0, 3.0, 1.5 })
    {
        result = Ai::ValidateAction(schema, { { 0.0, 0.0, value, 0.0 } });
        Check(result.m_Status == ExperimentStatus::InvalidInput && result.m_Applied == neutral, "invalid choice becomes neutral");
    }
}

void TestCategoricalPolicy()
{
    const auto schema = CreateChoiceSchema();
    AiStatus status = AiStatus::InvalidInput;
    const auto narrow = Ai::MlpModel::Create({ 2, {}, 4 }, 1, status);
    Check(Ai::MlpPolicy::Create(schema, narrow->CreateSnapshot(), status).has_value() == false && status == AiStatus::ShapeMismatch,
        "output uses category counts");
    const auto model = Ai::MlpModel::Create({ 2, {}, 7 }, 1, status);
    auto weights = std::make_shared<Ai::MlpWeights>(*model->CreateSnapshot());
    weights->m_Layers[0].m_Weight.Fill(0.0);
    const std::array<double, 7> outputs{ 0.5, 1.0, 3.0, 1.0, 2.0, 4.0, 4.0 };
    std::ranges::copy(outputs, weights->m_Layers[0].m_Bias.GetValues().begin());
    auto policy = Ai::MlpPolicy::Create(schema, weights, status);
    CheckStatus(status, AiStatus::Success, "choice policy");
    const Experiment::Observation observation{ { 1e12, -1e12 }, {} };
    Check(policy->Evaluate(observation).m_Action.m_Values == std::vector<double>{ 0.5, 1.0, 0.0, 0.0 }, "largest logit and tie");
    const std::array<bool, 5> allowed{ false, true, true, false, true };
    Check(policy->Evaluate(observation, allowed).m_Action.m_Values == std::vector<double>{ 0.5, 1.0, 2.0, 1.0 }, "allowed choices");
    const std::array<bool, 5> blocked{ true, true, true, false, false };
    const auto failed = policy->Evaluate(observation, blocked);
    Check(failed.m_Status == ExperimentStatus::InvalidInput && failed.m_Action.m_Values.empty(), "no available choice");
    Check(policy->Evaluate(observation, std::span<const bool>(allowed).first(4)).m_Status == ExperimentStatus::InvalidInput, "allowed size");
    Check(policy->Evaluate({ { std::numeric_limits<double>::infinity(), 0.0 }, {} }).m_Status == ExperimentStatus::NumericalFailure,
        "unbounded observation stays finite");
}

void TestCategoricalComparison()
{
    const auto schema = CreateChoiceSchema();
    const std::vector<Experiment::Observation> observations(4);
    Ai::ReplayPolicy reference({ { { 0, 0, 0, 0 } }, { { 0, 0, 0, 1 } }, { { 0, 1, 2, 1 } }, { { 0, 1, 2, 1 } } });
    Ai::ReplayPolicy candidate({ { { 0, 0, 0, 0 } }, { { 0, 0, 2, 1 } }, { { 0, 1, 2, 1 } }, { { 0, 1, 7, 1 } } });
    ExperimentStatus status = ExperimentStatus::InvalidInput;
    const auto result = Ai::ComparePolicies(schema, reference, candidate, observations, status);
    Check(status == ExperimentStatus::Success && result->m_ComparedCount == 3 && result->m_CandidateFailureCount == 1, "choice comparison");
    Check(result->m_BinaryActions.size() == 1 && result->m_CategoricalActions.size() == 2, "choice metrics count");
    const auto& horizontal = result->m_CategoricalActions[0];
    Check(Near(*horizontal.GetAccuracy(), 2.0 / 3.0, 1e-15) && *horizontal.GetRecall(0) == 0.5 && *horizontal.GetPrecision(2) == 0.5,
        "choice accuracy");
    Check(horizontal.GetRecall(1).has_value() == false && Ai::CategoricalActionMetrics{}.GetAccuracy().has_value() == false, "undefined choice metrics");
    Check(result->m_MeanSquaredError == 0.0, "category is not a continuous error");
}

struct ChoiceRule
{
    Ai::PolicyResult Evaluate(const Experiment::Observation& observation) const
    {
        const double x = observation.m_Values[0];
        const double y = observation.m_Values[1];
        const double horizontal = x < -0.5 ? 0.0 : (x > 0.5 ? 2.0 : 1.0);
        return { { { 0.25 * x, x * y > 0.0 ? 1.0 : 0.0, horizontal, y > 0.3 ? 1.0 : 0.0 } }, ExperimentStatus::Success };
    }
};

void TestCategoricalImitation()
{
    const auto schema = CreateChoiceSchema();
    const ChoiceRule rule;
    const auto create = [&rule](std::uint64_t seed, std::size_t count, Matrix& inputs, Matrix& targets)
    {
        Math::Xoshiro256StarStar engine(seed);
        std::vector<Experiment::Observation> observations;
        CheckStatus(inputs.Resize({ count, 2 }), AiStatus::Success, "choice inputs");
        CheckStatus(targets.Resize({ count, 4 }), AiStatus::Success, "choice targets");
        for (std::size_t row = 0; row < count; ++row)
        {
            observations.push_back({ { Math::SampleUniform(engine, -2.0, 2.0), Math::SampleUniform(engine, -2.0, 2.0) }, {} });
            std::ranges::copy(observations.back().m_Values, inputs.GetValues().begin() + static_cast<std::ptrdiff_t>(row * 2));
            std::ranges::copy(rule.Evaluate(observations.back()).m_Action.m_Values,
                targets.GetValues().begin() + static_cast<std::ptrdiff_t>(row * 4));
        }
        return observations;
    };
    Matrix inputs;
    Matrix targets;
    Matrix testInputs;
    Matrix testTargets;
    create(11, 1024, inputs, targets);
    const auto test = create(22, 1000, testInputs, testTargets);
    AiStatus status = AiStatus::InvalidInput;
    auto model = Ai::MlpModel::Create({ 2, { 16, 16 }, schema.GetModelOutputDimension(), Ai::Activation::Tanh }, 5, status);
    CheckStatus(status, AiStatus::Success, "choice model");
    Ai::TrainConfig config;
    config.m_Optimizer = { 0.05, 0.9, 5.0 };
    config.m_Loss.m_ContinuousDimension = schema.GetContinuousDimension();
    config.m_Loss.m_CategoryCounts = schema.GetCategoryCounts();
    config.m_MaxEpochs = 40;
    Ai::TrainMetrics metrics;
    CheckStatus(Ai::Train(config, { inputs.GetView(), inputs.GetView() }, {}, {}, *model, metrics), AiStatus::ShapeMismatch, "choice target columns");
    CheckStatus(Ai::Train(config, { inputs.GetView(), targets.GetView() }, {}, {}, *model, metrics), AiStatus::Success, "choice training");
    auto policy = Ai::MlpPolicy::Create(schema, model->CreateSnapshot(), status);
    CheckStatus(status, AiStatus::Success, "trained choice policy");

    ExperimentStatus comparisonStatus = ExperimentStatus::InvalidInput;
    const auto result = Ai::ComparePolicies(schema, rule, *policy, test, comparisonStatus);
    // 範囲外の番号や小数は失敗に数えるため、件数の一致で、どの観測でも1つの選択肢を選んだことを確認できます。
    Check(comparisonStatus == ExperimentStatus::Success && result->m_ComparedCount == test.size(), "one choice for every observation");
    for (const auto& choice : result->m_CategoricalActions)
    {
        const double majority = static_cast<double>(std::ranges::max(choice.m_ReferenceCounts)) / static_cast<double>(test.size());
        Check(*choice.GetAccuracy() > majority, "choice beats majority");
        Check(std::ranges::all_of(choice.m_MatchCounts, [](std::size_t count) { return count > 0; }), "every category is learned");
        std::printf("choice unseen: accuracy=%.4f majority=%.4f\n", *choice.GetAccuracy(), majority);
    }
}

struct TrackingData
{
    std::vector<Experiment::Observation> m_Observations;
    Matrix m_Inputs;
    Matrix m_Targets;
};

TrackingData CreateTrackingData(std::uint64_t seed, std::size_t count)
{
    TrackingData data;
    Math::Xoshiro256StarStar engine(seed);
    Ai::RulePolicy rule;
    CheckStatus(data.m_Inputs.Resize({ count, 4 }), AiStatus::Success, "tracking inputs");
    CheckStatus(data.m_Targets.Resize({ count, 3 }), AiStatus::Success, "tracking targets");
    for (std::size_t row = 0; row < count; ++row)
    {
        Experiment::Observation observation;
        for (std::size_t column = 0; column < 4; ++column)
        {
            // 位置は±8 m、速度はCharacterの走行速度の設定と同じ±5.5 m/sの範囲から選びます。
            const double range = column < 2 ? 8.0 : 5.5;
            observation.m_Values.push_back(Math::SampleUniform(engine, -range, range));
            data.m_Inputs(row, column) = observation.m_Values.back();
        }
        const auto action = rule.Evaluate(observation);
        Check(action.m_Status == ExperimentStatus::Success, "tracking teacher");
        for (std::size_t column = 0; column < 3; ++column)
        {
            data.m_Targets(row, column) = action.m_Action.m_Values[column];
        }
        data.m_Observations.push_back(std::move(observation));
    }
    return data;
}

void TestTrackingImitation()
{
    const auto schema = Ai::CreateTrackingPolicySchema();
    // 学習、検証、評価の観測は、互いに異なるseedから作ります。
    const auto training = CreateTrackingData(1001, 2048);
    const auto validation = CreateTrackingData(2002, 512);
    const auto test = CreateTrackingData(3003, 1024);

    AiStatus status = AiStatus::InvalidInput;
    auto model = Ai::MlpModel::Create({ 4, { 32, 32 }, 3, Ai::Activation::Tanh }, 42, status);
    CheckStatus(status, AiStatus::Success, "tracking model");
    Ai::TrainConfig config;
    config.m_Optimizer = { 0.05, 0.9, 5.0 };
    config.m_Loss.m_ContinuousDimension = schema.GetContinuousDimension();
    config.m_MaxEpochs = 60;
    config.m_BatchSize = 32;
    config.m_ShuffleSeed = 77;
    Ai::TrainMetrics metrics;
    const auto begin = std::chrono::steady_clock::now();
    CheckStatus(Ai::Train(config, { training.m_Inputs.GetView(), training.m_Targets.GetView() },
        { validation.m_Inputs.GetView(), validation.m_Targets.GetView() }, {}, *model, metrics), AiStatus::Success, "tracking training");
    const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - begin;

    auto policy = Ai::MlpPolicy::Create(schema, model->CreateSnapshot(), status);
    CheckStatus(status, AiStatus::Success, "tracking policy");
    Ai::RulePolicy rule;
    // 平均との比較では、Runは学習データの多数派のクラスを返します。
    MeanPolicy mean{ { { 0.0, 0.0, 0.0 } } };
    for (std::size_t row = 0; row < training.m_Observations.size(); ++row)
    {
        for (std::size_t column = 0; column < 3; ++column)
        {
            mean.m_Action.m_Values[column] += training.m_Targets(row, column) / static_cast<double>(training.m_Observations.size());
        }
    }
    mean.m_Action.m_Values[2] = mean.m_Action.m_Values[2] >= 0.5 ? 1.0 : 0.0;

    ExperimentStatus comparisonStatus = ExperimentStatus::InvalidInput;
    const auto modelResult = Ai::ComparePolicies(schema, rule, *policy, test.m_Observations, comparisonStatus);
    Check(comparisonStatus == ExperimentStatus::Success && modelResult->m_ComparedCount == 1024, "model comparison");
    const auto meanResult = Ai::ComparePolicies(schema, rule, mean, test.m_Observations, comparisonStatus);
    Check(comparisonStatus == ExperimentStatus::Success && meanResult->m_ComparedCount == 1024, "mean comparison");
    Check(modelResult->m_MeanSquaredError < meanResult->m_MeanSquaredError, "model beats mean action on unseen seed");
    const auto& modelRun = modelResult->m_BinaryActions[0];
    const auto& meanRun = meanResult->m_BinaryActions[0];
    Check(modelRun.m_TruePositive + modelRun.m_TrueNegative > meanRun.m_TruePositive + meanRun.m_TrueNegative, "model beats majority run");
    // 多数派だけを返すモデルでは満たせない条件です。
    Check(modelRun.m_TruePositive > 0 && modelRun.m_TrueNegative > 0, "model predicts both classes");
    std::printf("tracking unseen: model mse=%.6g mae=%.6g, mean action mse=%.6g mae=%.6g\n", modelResult->m_MeanSquaredError,
        modelResult->m_MeanAbsoluteError, meanResult->m_MeanSquaredError, meanResult->m_MeanAbsoluteError);
    std::printf("run: model precision=%.4f recall=%.4f f1=%.4f, majority f1=%.4f\n", modelRun.GetPrecision().value_or(-1.0),
        modelRun.GetRecall().value_or(-1.0), modelRun.GetF1().value_or(-1.0), meanRun.GetF1().value_or(-1.0));
    std::printf("training: epochs=%zu steps=%llu initial=%.6g final=%.6g validation=%.6g time=%.1f ms\n", metrics.m_Epochs.size(),
        static_cast<unsigned long long>(metrics.m_StepCount), metrics.m_InitialLoss.m_Total,
        metrics.m_Epochs.back().m_TrainLoss.m_Total, metrics.m_Epochs.back().m_ValidationLoss->m_Total, elapsed.count());

    std::vector<double> times;
    double checksum = 0.0;
    for (std::size_t index = 0; index < 20000; ++index)
    {
        const auto& observation = test.m_Observations[index % test.m_Observations.size()];
        const auto start = std::chrono::steady_clock::now();
        const auto result = policy->Evaluate(observation);
        times.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count());
        checksum += result.m_Action.m_Values[0];
    }
    std::ranges::sort(times);
    std::printf("inference [4,32,32,3] B=1: p50=%.2f us p95=%.2f us (checksum %.3g)\n", times[times.size() / 2],
        times[times.size() * 95 / 100], checksum);
}

void TestMlpPolicy()
{
    const auto schema = Ai::CreateTrackingPolicySchema();
    AiStatus status = AiStatus::Success;
    const auto model = Ai::MlpModel::Create({ 4, { 8 }, 3 }, 1, status);
    CheckStatus(status, AiStatus::Success, "policy model");
    const auto weights = model->CreateSnapshot();
    Check(Ai::MlpPolicy::Create(schema, nullptr, status).has_value() == false && status == AiStatus::InvalidInput, "null weights");
    Check(Ai::MlpPolicy::Create({}, weights, status).has_value() == false && status == AiStatus::InvalidInput, "invalid schema");
    const auto otherModel = Ai::MlpModel::Create({ 5, { 8 }, 3 }, 1, status);
    Check(Ai::MlpPolicy::Create(schema, otherModel->CreateSnapshot(), status).has_value() == false
        && status == AiStatus::ShapeMismatch, "weight dimension");
    auto broken = std::make_shared<Ai::MlpWeights>(*weights);
    broken->m_Layers[0].m_Weight.Fill(std::numeric_limits<double>::infinity());
    Check(Ai::MlpPolicy::Create(schema, broken, status).has_value() == false && status == AiStatus::NonFiniteInput, "nonfinite weights");

    auto policy = Ai::MlpPolicy::Create(schema, weights, status);
    CheckStatus(status, AiStatus::Success, "policy");
    const Experiment::Observation observation{ { 1.0, 2.0, 0.5, -0.5 }, {} };
    const auto first = policy->Evaluate(observation);
    Check(first.m_Status == ExperimentStatus::Success && first.m_Action.m_Values.size() == 3, "evaluate");
    Check(first.m_Action.m_Values[2] == 0.0 || first.m_Action.m_Values[2] == 1.0, "binary output");
    Check(policy->Evaluate(observation).m_Action == first.m_Action, "repeat inference");
    CheckStatus(policy->ReplaceWeights(broken), AiStatus::NonFiniteInput, "reject replacement");
    Check(policy->Evaluate(observation).m_Action == first.m_Action, "old weights stay active");
    Check(policy->Evaluate({ { 1.0 }, {} }).m_Status == ExperimentStatus::InvalidInput, "observation size");
    Check(policy->Evaluate({ observation.m_Values, { true, false, false, false } }).m_Status == ExperimentStatus::Partial, "missing value");
    Check(policy->Evaluate({ { 1.0, std::nan(""), 0.0, 0.0 }, {} }).m_Status == ExperimentStatus::NumericalFailure, "nonfinite value");

    // Binaryの境界と、連続値を制限せずに返すことを、バイアスだけのモデルで確認します。
    auto constant = std::make_shared<Ai::MlpWeights>(*weights);
    for (auto& layer : constant->m_Layers)
    {
        layer.m_Weight.Fill(0.0);
        layer.m_Bias.Fill(0.0);
    }
    constant->m_Layers.back().m_Bias(0, 0) = 3.0;
    CheckStatus(policy->ReplaceWeights(constant), AiStatus::Success, "replace weights");
    Check(policy->Evaluate(observation).m_Action.m_Values == std::vector<double>{ 3.0, 0.0, 0.0 }, "raw continuous and zero logit");
}

void TestComparison()
{
    const auto schema = Ai::CreateTrackingPolicySchema();
    const std::vector<Experiment::Observation> observations(5);
    Ai::ReplayPolicy reference({ { { 1, 0, 1 } }, { { 0, 0, 1 } }, { { 0, 0, 0 } }, { { 0, 0, 0 } } });
    Ai::ReplayPolicy candidate({ { { 0, 0, 1 } }, { { 0, 0, 0 } }, { { 0, 0.5, 1 } }, { { 0, 0, 0.5 } } });
    ExperimentStatus status = ExperimentStatus::InvalidInput;
    const auto result = Ai::ComparePolicies(schema, reference, candidate, observations, status);
    Check(status == ExperimentStatus::Success && result->m_ComparedCount == 3, "compared count");
    Check(result->m_ReferenceFailureCount == 1 && result->m_CandidateFailureCount == 2, "failure count");
    Check(Near(result->m_MeanSquaredError, 1.25 / 6, 1e-15) && Near(result->m_MeanAbsoluteError, 1.5 / 6, 1e-15), "action errors");
    const auto& run = result->m_BinaryActions[0];
    Check(run.m_TruePositive == 1 && run.m_FalseNegative == 1 && run.m_FalsePositive == 1 && run.m_TrueNegative == 0, "confusion counts");
    Check(*run.GetPrecision() == 0.5 && *run.GetRecall() == 0.5 && *run.GetF1() == 0.5, "precision recall f1");
    Check(Ai::BinaryActionMetrics{}.GetPrecision().has_value() == false, "undefined precision");
    Check(Ai::ComparePolicies(schema, reference, candidate, {}, status).has_value() == false
        && status == ExperimentStatus::InvalidInput, "empty comparison");
}
}

int main()
{
    TestSchema();
    TestActionValidator();
    TestRuleAndReplay();
    TestMlpPolicy();
    TestComparison();
    TestCategoricalSchema();
    TestCategoricalPolicy();
    TestCategoricalComparison();
    TestCategoricalImitation();
    TestTrackingImitation();
    return AiTest::Report("AiPolicyTests");
}
