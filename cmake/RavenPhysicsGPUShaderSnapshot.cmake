# ビルド中に実行する。INPUTSのファイルを順につないだ写しを、OUTPUTへ書く。
file(WRITE "${OUTPUT}" "")
foreach(input IN LISTS INPUTS)
    file(READ "${input}" text)
    file(APPEND "${OUTPUT}" "${text}")
endforeach()
