# Fracture — 分野別保存則

状態: レビュー用理論仕様案（Phase 0）

共通規約: [Balance Law](../Fundamentals/BalanceLaw.md)、[Local Conservation](../Continuum/LocalConservation.md)。

## 分裂時の保存
親質量 M、重心 C、破片重心 C_i、r_i=C_i−C。Σm_i=M、Σm_i r_i=0、I_parent=Σ[I_i+m_i((r_i·r_i)1−r_i r_iᵀ)]（同一世界座標）。均一密度なら m_i=ρV_i。総体積と重複・欠落を検査してから必要に応じ質量正規化する。
同一時刻・同一姿勢で追加力積なしに v_i=v+ω×r_i、ω_i=ω とすれば上記条件の下で P,L および分裂瞬間の剛体運動エネルギーが一致する。破片の追加速度は Σm_iΔv_i=0、Σ(r_i×m_iΔv_i+I_iΔω_i)=0 を満たす必要がある。追加運動エネルギーの供給元を明示する。
## 破壊仕事
エネルギー解放率 G=−∂Π/∂A（適切な荷重条件）、進展条件 G≥Gc。Gc の面積規約を明示し、表面形成・塑性・熱を二重計上しない。損傷 D∈[0,1] の例 E_eff=(1−D)E₀。応力閾値・bond 力積閾値は破壊判定モデルであって保存則ではない。
## Ravenと検証
専用 Fracture ディレクトリは今回の tree 調査で確認されない。既存剛体・接触・XPBD を利用候補とし、Delaunay/Voronoi を前提にしない。最初は事前分割 Box の質量特性・分裂前後診断、次に bond graph と damage、後に形状分割。検証: 静止・並進・回転分裂、非均一質量、外部力積、破壊仕事、トポロジ変更。
