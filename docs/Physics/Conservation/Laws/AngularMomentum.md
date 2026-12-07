# AngularMomentum

状態: レビュー用理論仕様案（Phase 0）

固定慣性原点 O で L=Σ(r×mv+I_Cω) [kg m²/s]（質点は自転項なし）。微分し内部トルクが相殺されれば dL/dt=τext。角力積 (x−O)×J。慣性テンソル $I_C=\int\rho[(r\cdot r)1-rr^T]dV$、平行軸 $I_O=I_C+M[(d\cdot d)1-dd^T]$。全項を同一座標系で集計。通常の非極性連続体では対称応力から角運動量収支を導出。Raven: Astro/OrbitalDiagnostics.cpp は公転成分、RigidBodyDynamics.h は慣性計算。検証: トルクなしの非球形剛体、作用点付き力積、回転分裂。
