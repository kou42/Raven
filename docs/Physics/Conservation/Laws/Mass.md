# Mass

状態: レビュー用理論仕様案（Phase 0）

古典質量 M=Σm [kg]。固定体積で流出入から $\partial_t\rho+\nabla\cdot(\rho v)=0$。物質微分は Dρ/Dt+ρ div v=0。非圧縮では div v=0。有限体積更新 M_i'=M_i−Δt Σ_f F_f A_f（外向き面）。共有面は同一流束を逆符号で適用。破片質量 m_i=M V_i/ΣV_j（均一密度）；元体積との一致も別途検証。相対論的静止質量は普遍的保存量ではない。Raven: Fluid/FluidParticle.h に Mass。テスト: 閉鎖系、流出入、分裂。
