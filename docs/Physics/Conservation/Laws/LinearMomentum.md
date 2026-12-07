# LinearMomentum

状態: レビュー用理論仕様案（Phase 0）

P=Σmv [kg m/s]。Newton の法則を加算し内部力が逆符号なら dP/dt=ΣFext。力積 J=∫Fdt、ΔP=J。連続体では $\partial_t(\rho v)+\nabla\cdot(\rho v\otimes v-\sigma)=\rho b$。離散残差 Pafter−Pbefore−Jext−Jboundary（正味流入）。静的壁は外部リザーバとして扱う。Raven: RigidBodyDynamics.h、FluidParticle.h、Astro/OrbitalDiagnostics.cpp。検証: 非弾性衝突、外力積、流体剛体交換。
