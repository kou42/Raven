# Mass Properties 詳細設計 — MP01
基準 master eb5198651d8b88f13bb1ba16c5b58387b0316a89、PR #475 merged。CC01 の ConservationVector3 (m_X/m_Y/m_Z double), ConservationValidity を再利用。既存 RigidBodyDynamics.h, Scene/Components.h, Audit/MassProperties.md を確認。MP01 は今回のmilestone名で、監査のMP01〜10は旧テストID。
## 責務
Physics/Conservation/MassProperties/ に純粋計算を配置。namespace Raven::ph::conservation。Coreと標準ライブラリのみ依存。ECS/Collider/Transform/Solver/Astroへの依存なし。物理質量は正の有限値、逆質量や可動性とは独立。既存静的物体のMass=0を物理質量と解釈しない。既存Capsule円柱近似、Sphere world offset、Box/Capsule local offset、Transform Scale非連動を変更しない。
## 型とAPI候補
MassProperties.h: MassProperties { double m_Volume, m_Mass; ConservationVector3 m_CenterOfMass; SymmetricInertiaTensor m_InertiaAtCenter; }; MassPropertiesResult { ConservationValidity m_Validity=Missing; optional<MassProperties> m_Value; }; SymmetricInertiaTensor は double XX YY ZZ XY XZ YZ（m_ prefix）、非対角はテンソル成分そのもの（積慣性の負符号を含む）。InertiaTensor.h/.cpp に回転・平行軸、PrimitiveMassProperties.h/.cpp にBox/Sphere/Capsule、CompositeMassProperties.h/.cpp に合成。Rotation3 は既存汎用double回転型を調査、なければ3x3 row-major double値型を局所定義。列ベクトル、local→parent、右手系。回転は R^T R≈Id, det R≈+1、許容値は明示有限非負（テスト例1e-12、過大値を許さない契約を決める）。暗黙正規化・scale・reflection禁止。
入力は名前付き MassInput { kind Mass/Density; value } 等で排他的に指定。各形状 ComputeBoxMassProperties(halfExtents,input), ComputeSphereMassProperties(radius,input), ComputeCapsuleMassProperties(radius,halfLength,input)。中心は形状原点、SI。V>0、M>0、rho=M/V。密度は派生量（複合は平均密度のみ）。質量指定 M、密度指定 M=rho V。無効結果に値なし。寸法負値/ゼロ（capsule h=0のみ許可）、非有限、overflow/underflowで正の量が0になる場合は拒否。有限入力の表現不能はArithmeticOverflow（underflowも含む旨明記）、負寸法等InvalidInput、NaN/Inf NonFinite。固定絶対epsilonで小形状を拒否しない。極端な入力の中間overflowは明示失敗可。結果の有限性と正の対角、物理的半正定値・主慣性三角不等式を確認（丸め許容は尺度相対、恣意的clamp禁止）。任意外部テンソル入力は検証するか生成済み値型に制限。逆慣性・一般逆行列は後続Solver統合で扱う。
## 解析式
I_C=∫rho[(r·r)Id−rr^T]dV。Box half extents a,b,c: V=8abc; Ixx=M(b²+c²)/3, Iyy=M(a²+c²)/3, Izz=M(a²+b²)/3。Sphere: V=4πr³/3; I=2Mr²/5 Id。
Capsule local Y, radius r>0, center segment half length h>=0. Vc=2πr²h, Vs=4πr³/3, V=Vc+Vs, Mc=M Vc/V, Ms=M Vs/V（両半球合計）。各半球COMは球中心から3r/8、半球自身COM横慣性=(83/320)Mh r²、軸慣性=(2/5)Mh r²。円柱と半球を合成:
Iyy=(Mc/2+2Ms/5)r²;
Ixx=Izz=Mc(3r²+4h²)/12+Ms(2r²/5+h²+3hr/4)。
h=0 は球と一致。半球の横慣性を球中心基準の2/5 Mh r²と混同しない。
## 回転・平行軸・複合
I_parent=R I_local R^T。I_O=I_C+M[(d·d)Id−dd^T], d=C−O。ShiftInertiaFromCenter は中心→指定点のみ、逆方向を暗黙に提供しない。回転と移動は別API。CompositePart { MassProperties, rotation, translation }、span<const CompositePart>、空はInvalidInput。Ci=Ri ci+ti、M=Σmi、V=ΣVi、C=Σmi Ci/M、I_C=Σ[Ri Ii Ri^T+mi(|Ci−C|²Id−(Ci−C)(Ci−C)^T)]。2pass、基準点相対の重心計算を推奨、巨大座標の相殺/overflowを検証。合成は重複しない物質領域の加算（または意図的な重ね合わせモデル）であり幾何unionではない。重複検出なし、呼び出し側責務。異密度可、体積和は物質体積。全part同じparent frame、単位SI、変換は剛体のみ。失敗時部分結果を返さない。質量0の点質量や体積0の点質量は今回非対象。
## テスト
MP01-T01 Box a=1,b=2,c=3,M=12: V=48,I=(52,40,20)。T02 Sphere r=2,M=5: V=32π/3,I=8。T03 density/mass同値、寸法倍率 s: V s³, 固定M I s², 固定rho I s⁵。T04 Capsule h=0球極限、r=h=1,M=10: Mc=6,Ms=4,Iyy=4.6,Ixx=Izz=12.1（円柱3.5、半球8.6）。T05 shift M=2,d=(1,2,3): 加算対角(26,20,10), 非対角(-4,-6,-12)。T06 90deg Z回転でBox Ixx/Iyy交換、45degでXY=(52−40)/2=6、trace不変。T07 同一r=1球2個 m=1,3 at x=0,4: M=4,C=(3,0,0), I=(1.6,13.6,13.6), V=8π/3。T08 回転/移動合成、単一part、順序交換、共通平行移動で中心慣性不変。T09 負/ゼロ寸法・質量・密度、空、NaN/Inf、未知kind、非正規回転/reflection、無効part。T10 overflow/underflow、微小有限形状、巨大平行移動、結果なし。T11 既存CC01/Physics回帰。数値比較は量ごとabs+rel、テスト用のみ。解析値の計算を実装と同じ関数に依存させない。
## 非対象
Mesh/convex積分、点質量、非均質連続密度、重複union、逆慣性、ECS COM移行、既存Solver修正、破壊、GPU。後続MP02でRigidBody統合の影響範囲と承認を別途設計。
