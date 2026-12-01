// counts は呼び出し側で Bin 数以上の共有配列として宣言する。
// 初期化の前後と読み出し前には、全レーンを同じ Barrier に参加させる。
void ClearGroupHistogram(uint lane, uint bins)
{
    for (uint bin = lane; bin < bins; bin += 64u)
    {
        counts[bin] = 0u;
    }
    HISTOGRAM_GROUP_SYNC();
}

void AddGroupHistogram(uint bin, uint bins)
{
    if (bin < bins)
    {
        HISTOGRAM_GROUP_ADD(counts[bin], 1u);
    }
}
