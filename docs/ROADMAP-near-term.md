# StonePotatoes 近期路線圖（v0.1 → v0.3）

> 本文件是**可執行的近期計畫**，以 GitHub issues #3–#15 與里程碑為單位追蹤。
> 長期 14 階段願景（Phase 0–13）仍保留於根目錄 [`ROADMAP.md`](../ROADMAP.md)。
> 最後更新：2026-12-15（台北時間）

## 0. 現況快照

| 區塊 | 位置 | 狀態 | 測試／CI |
|---|---|---|---|
| C++ 引擎核心（core / ecs / game / math / iqgpu / gpu / ai / world） | `src/` | 可運作；含 ECS、Game/Scene lifecycle、wave 平行排程、IQGPU CPU 後端、Vulkan 計算後端、NPC 切片、程序化世界串流 | `ctest` 預設註冊 14 項（Linux Vulkan/Xvfb 環境另加 2 項；Vulkan 無 GPU 時 unit 測試 Skipped） |
| C++ 未完成模組 | `src/{rendering,physics,civilization,networking,editor}` | rendering 已有 Vulkan/ImGui 2D atlas 精靈與 viewport offscreen culling、CPU 投影三角面後備、可選 Vulkan 深度測試 indexed mesh、per-pixel metallic-roughness shading、affine instance transforms、持久 GPU 網格與呈現完成後延遲回收；具備裝置能力偵測的 Vulkan dynamic rendering 路徑及 Vulkan 1.1 render-pass fallback；sprite 與 indexed mesh 提交 benchmark 可記錄同機基準，但尚未取得 indexed mesh 的本機執行數據；editor 的核心 entity 編輯切片已完成，含獨立 ECS hierarchy、建立／選取／刪除／改名、標籤存檔載入與 Inspector 身分資訊；physics 的 Phase 4 核心切片已完成，含固定 tick、旋轉 OBB 接觸、摩擦／恢復係數與平移／旋轉 swept CCD；civilization 已提供可安裝 stock-flow、跨品項批次結算與受上限約束的貨幣發行／銷毀模型、單區域 demographic 與 annual age-cohort population model、logistic 普查曲線校準工具，以及有向外交關係與有限期條約模型、月度軍事補給／損耗與多回合同步交戰解析模型；networking 的 Phase 9 lockstep 核心切片已完成並可安裝；完整子系統仍在後續路線圖 | `renderer3d_geometry_unit`、`editor_session_unit`、`editor_runtime_smoke`（Vulkan/Xvfb）、`physics_fixed_tick_unit`、`ported_utils_unit`、`install_consumer` |
| C++ 文明整合驗收（Issue #13，已完成） | `tests/install_consumer/`、`tests/unit/test_scale.cpp` | Issue #13 的子目標已完成；外部安裝 consumer 以固定 seed 重播 12 個月、雙文明雙區域人口／經濟／文化／外交／軍事／選舉情境，並檢查逐月歷史與狀態不變量；另有 10,000 NPC + 10,000 food、10 ticks 的空間格基準；獨立可玩 demo 見 Issue #142，Phase 7 仍未完成 | CI `install_consumer`、`scale_unit`；平台實測見下方 |
| 可玩的文明垂直切片（Issue #142） | `examples/civilization_demo.cpp` | 2D ImGui 回合制 demo，提供兩個區域狀態、政策選擇、逐月事件與勝敗條件；`--smoke`/`--smoke-loss` 無視窗驗證確定性與兩種終局 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 可玩的引擎 Runtime／Physics2D 垂直切片（Issue #192、#194、#196、#198、#200、#202、#204） | `examples/game_slice_demo.cpp`、`tests/install_consumer/main.cpp` | 2D 收集遊戲以 WASD、Renderer/ImGui、固定步長 `API::Runtime`、`Game::Scene`、ECS 與 `Physics2DSystem` 串成一條流程；玩家受靜態邊界阻擋，能推動上方支線箱子壓下開關並打開閘門；必須收集全部晶體、開閘並抵達出口才能獲勝；Physics2D 接觸事件於世界 tick 結束分派；headless smoke 和安裝後 consumer 驗收未收齊晶體、關閘狀態下不能獲勝，以及開閘後通關、邊界碰撞與重新開始；Platform/Renderer 仍不屬安裝 SDK | `game_slice_demo_smoke`、CI `install_consumer` |
| 文明 demo 存檔與恢復（Issue #144、#146） | `examples/civilization_demo.cpp` | 版本化 seed/指令 log，可載入後重播恢復並繼續；headless smoke 實際測試磁碟往返、壞檔不覆蓋局面，結束清除暫存檔；未知版本、非法/截斷/過大存檔安全拒絕 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 選舉提示（Issue #148） | `examples/civilization_demo.cpp` | 顯示任期進度與選舉倒數，標明候選人選擇只在任期到期時生效；headless smoke 驗證倒數及到期前/到期時的領袖結果 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 選舉結果（Issue #150） | `examples/civilization_demo.cpp` | 事件與 UI 顯示勝者和總票數；headless smoke 驗證領袖、票數及事件紀錄 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 政策影響預覽（Issue #152） | `examples/civilization_demo.cpp` | 複製目前模型狀態預演下次推進，顯示兩區人口、糧食、國庫與兵力變化；Smoke 驗證不改正式狀態且預估與實際結果一致 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 和平條約狀態（Issue #154） | `examples/civilization_demo.cpp` | 顯示和平條約剩餘月數；活躍期間停用簽署，過期後可重新簽署；Smoke 驗證倒數、到期與續簽 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 條約宣戰閘門（Issue #156） | `examples/civilization_demo.cpp` | 有效不侵犯條約會阻止宣戰，過期後可記錄並重播戰爭狀態；存檔 v2 保留 v1 讀取相容；首次戰鬥報告見 Issue #158 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 首場戰鬥報告（Issue #158） | `examples/civilization_demo.cpp` | 宣戰時解析首輪同步齊射，顯示累計傷亡、存活兵力與回合數，並由指令重播確定性重建 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 套用戰鬥傷亡（Issue #160） | `examples/civilization_demo.cpp` | 以 `SDModel::AddEvent` 安排每輪一次性兵力損失，於下一回合與正常招募、損耗合併結算 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 月度持續交戰（Issue #162） | `examples/civilization_demo.cpp` | 宣戰首輪後，每次月度 Advance 再解析一輪同步齊射；累計傷亡、存活兵力、交戰狀態與結束結果皆由指令 log 確定性重播；不含增援、戰術選擇、兵種或多戰線 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 戰鬥補給效果（Issue #164） | `examples/civilization_demo.cpp` | 每輪按存活部隊扣列一個月的額外口糧；儲備不足時士氣傷害因子在 50–100% 間縮放，並顯示庫存、戰備度與補給成本；由命令重播確定性恢復 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 戰鬥姿態（Issue #166） | `examples/civilization_demo.cpp` | 平衡／進攻／防守姿態改變宣戰及每月交戰；月度預覽採用選定姿態；存檔 v3 記錄姿態並保留 v1/v2 讀取相容 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 對手戰術決策（Issue #168） | `examples/civilization_demo.cpp` | Southbank 依相對兵力與戰備度確定性選擇防守／平衡／進攻，套用對應傷害修正並記錄決策原因；天候納入後仍由狀態重算，不變更存檔格式 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 河岸地形減傷（Issue #170） | `examples/civilization_demo.cpp` | 戰鬥固定發生於 Southbank 河口，防守方獲 15% 地形減傷；防守姿態再疊加 25 個百分點；畫面／戰報分開顯示地形及有效保護率；預覽與重播一致，不變更存檔格式 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 可選戰場（Issue #172） | `examples/civilization_demo.cpp` | 宣戰前選河口、平原或北方高地，分別讓 Southbank／中立／Northland 取得 15% 保護；防守姿態額外疊加 25 個百分點；宣戰 log 記錄地形；存檔 v4 記錄地形選擇，v5 延續記錄並新增編成選擇；保留 v1-v4 載入相容 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 戰場天候與適應戰術（Issue #174、#176、#178） | `examples/civilization_demo.cpp` | 月份導出 Clear/Rain/Rain/Snow 的確定性週期；雨天加強河岸防守並降 10% 戰備度、戰場補給 x1.2，雪天加強高地攻方防護並降 20% 戰備度、戰場補給 x1.4；Southbank AI 先處理低戰備與明顯兵力劣勢，再依攻守有效防護差選擇防守並記錄原因；顯示下月預報與本輪補給成本，不改存檔格式 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 先攻兵種交戰（Issue #180） | `examples/civilization_demo.cpp` | Northland 步兵／斥候與 Southbank 步兵／弓手使用既有先攻兵種解析；編成按初始兵力固定比例導出，逐月保存各兵種存活數，傷亡同步至軍隊存量；日誌／面板顯示兵種組成與傷亡，不新增存檔欄位 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 可選兵種編成（Issue #182） | `examples/civilization_demo.cpp` | 開戰前可選 Balanced 75/25、Vanguard 55/45、Infantry Line 90/10 步兵／斥候比例；選擇寫入 v5 action log，v1-v4 載入預設 Balanced；開戰後編成鎖定，AI 的步兵／弓手組成維持固定 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| Southbank AI 適應兵種編成（Issue #184） | `examples/civilization_demo.cpp` | 開戰時依玩家編成選 Balanced 80/20、Archer Screen 65/35 或 Infantry Line 90/10 步兵／弓手比例；由已記錄的玩家選擇確定性推導，總兵力守恆、戰報及 UI 顯示回應與原因；不改存檔格式 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 開戰前編成預覽（Issue #186） | `examples/civilization_demo.cpp` | 對三種編成各用遊戲狀態副本模擬首輪，套用當前戰場／天候／供應／姿態及 AI 反制，並排顯示雙方傷亡；不修改正式狀態、action log 或存檔格式 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 編成傷亡差比較（Issue #188） | `examples/civilization_demo.cpp` | 三種編成顯示雙方首輪傷亡及相對 Balanced 的差值，另以 Southbank 傷亡率減 Northland 傷亡率呈現交換比並標出最高者；沿用開戰前狀態副本預覽，不修改戰鬥規則、正式狀態、action log 或存檔格式 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| 文明 demo 編成預測 smoke 驗收（Issue #190） | `examples/civilization_demo.cpp` | 無視窗 smoke 共用 UI 的比較計算，驗證三種編成順序、相對 Balanced 傷亡差、傷亡率交換百分點、最佳編成標示及預測不改正式狀態 | `civilization_demo_smoke`、`civilization_demo_loss_smoke` |
| self_developing_agent | `tools/self_developing_agent/` | 實驗性獨立開發工具；不連結至遊戲執行檔 | CMake target `StonePotatoesSelfDevelopingAgent` |
| web3-agent（Java 25） | `web3-agent/` | 可運作；EIP-1559、合約、P2P、LLM | `mvn test`（離線）+ 可選 Anvil/LLM 整合測試 |
| web3-ide（Spring Boot 3.5 / Cloud 2025.0 + Vue） | `web3-ide/` | 可建置；agent-service 可啟動，其他服務為骨架 | agent-service 冒煙測試 + 密碼 fail-fast 檢查 |

已提供可安裝的 headless CMake 套件 targets：`StonePotatoes::Core`、`StonePotatoes::ECS`、`StonePotatoes::Physics`、`StonePotatoes::Civilization`、`StonePotatoes::Networking`、`StonePotatoes::Game`、`StonePotatoes::CppAPI`、`StonePotatoes::Data`、`StonePotatoes::Math`、`StonePotatoes::AI`、`StonePotatoes::World`。C++ 應用可包含 `<api/cpp/StonePotatoes.h>`，使用 `StonePotatoes::API::Runtime` 設定 ECS、掛載場景並控制啟停／更新。`install_consumer` 會在獨立 CMake 專案連結公開 facade，另驗證 PluginManager 依賴載入與反向卸載、場景進出與延遲切換、變動／固定步長更新、Physics2D 固定 tick 力與重力積分／高速撞牆／摩擦、文明經濟存量同步轉移／事件／KPI 探針、lockstep 初始延遲與 peer 指令同步／checksum mismatch、存檔往返與錯誤存檔拒絕且不改變既有世界，以及資產文字／binary 載入、快取失效、舊 handle 存活和根目錄限制；GLFW 視窗層仍只供 repo 內建置使用。Lua/Python/Rust 綁定仍延後至有具體需求。

遊戲主程式建置輸出固定在 `build/bin/<Config>/StonePotatoes[.exe]`（Visual Studio 多組態）或 `build/bin/StonePotatoes`（單組態）；`cmake --install` 會將遊戲、headless C++ 開發套件與文件整理到安裝前綴，`cpack` 會在 `build/packages/` 產生 ZIP（Windows）或 TGZ（Linux/macOS）。`self_developing_agent` 是開發工具，不會打進遊戲套件。

### Issue #13 現況與範圍

Phase 7 的人口、經濟、文化、外交、軍事與政治仍是可組合 API 切片，尚非完整文明遊戲。安裝後 consumer 可執行 12 個月的確定性雙文明／雙區域情境，逐月記錄居民、庫存、貨幣、部隊、文化、關係、條約與領袖狀態，並以相同 seed 重播比對。Issue #13 的既定子目標與整合驗收已完成並關閉。Issue #142 提供 2D 回合制互動 demo，展示政策操作、即時模型狀態、事件紀錄與勝敗；它是最小可玩切片，Phase 7 完整遊戲化仍在 roadmap。CI 的 10,000 NPC + 10,000 food、10-tick spatial-grid benchmark（seed `88172645463325252`）初始實測：Ubuntu 24.04/GCC Release 為 5.846 ms/tick、14.73 MiB peak working set；Windows x64/MSVC Release 為 8.703 ms/tick、14.87 MiB。自動預算為 2,000 ms/tick 與 512 MiB；CI summary 每次記錄實際環境與結果。

## 1. 里程碑

### v0.1 基礎模組（Phase 1–2 收尾）
目標：引擎核心沒有「回傳 Unknown / LOG_ERROR TODO」的假實作；可被外部專案以 `cmake --install` 使用。

| Issue | 主題 | 備註 |
|---|---|---|
| #3 | PluginManager 外掛系統 | 已由 PR #18 完成並關閉；具依賴排序、生命週期、動態載入與單元測試；安裝後 public API 驗收補充中 |
| #4 | `SystemScheduler::UnregisterSystem` | 已支援更新期間延遲移除，並呼叫可選的 `Shutdown(world)` |
| #5 | 多尺度時間 + OS 版本偵測 | 已完成：明確 delta 決定性推進、多尺度累積時間與原生 OS 版本識別 |
| #6 | game 模組 | 核心範圍已完成：headless Game/Scene lifecycle、逐幀邊界切換、可選固定步長及補步上限、設定驅動視窗與正常主迴圈。場景資源生命週期屬後續增量，不阻擋本 issue 完成 |
| #7 | data 模組（資產、設定、存檔） | 核心範圍已完成：存檔 v1 格式及錯誤輸入拒絕、`AssetCache` 根目錄限制與 binary/text 載入和快取失效。既有 `ConfigManager` 保留在 `core`，不因本 issue 搬移模組 |
| #8 | API 綁定（C++/Lua/Python/Rust） | C++ headless facade 與安裝後 consumer 驗收已實作；Lua/Python/Rust bindings 延後，未建立假 target |
| #9 | 清理殘留 stub | 移除沒有實作與消費者的 `src/agent`、Python/Lua API targets；NPC 行為由 `src/ai` 負責，未來需要獨立 agent API 時再新增明確子模組 |

**完成條件**：上述 issue 關閉；CI 全綠；覆蓋率不低於 75%。

### v0.2 可視化與模擬（Phase 3–6）
| Issue | 主題 | 備註 |
|---|---|---|
| #10 | rendering | [基礎切片完成] 共用 Vulkan context、swapchain 呈現、ImGui Vulkan 與既有點／圓 2D API 已接入正式 Renderer；新增 RGBA8 atlas texture handle、UV sprite、旋轉／tint、layer sorting 及整數 tick 驅動的 loop/one-shot atlas animation，透過 Dear ImGui 動態貼圖支援 Vulkan/OpenGL fallback，並提供共用 atlas 動畫 demo 驗收；另有透視相機、視錐裁切的 CPU 三角面與單方向光 Cook-Torrance metallic-roughness 材質切片。Issue #206 加入 Vulkan indexed opaque mesh、深度格式探測與每張 swapchain image 的 depth attachment；Issue #208 加入 per-pixel Cook-Torrance metallic-roughness shading、法線輸入與共享場景光照 UBO，CI 軟體裝置 demo 對比金屬與粗糙 dielectric；CPU-only 建置沿用三角面後備。Issue #210 新增 sprite 提交基準；Issue #212 加入 indexed mesh affine model transform 與 PBR inverse-transpose normal 轉換；Issue #214 新增持久 Vulkan mesh buffer 與 renderer-owned handle；Issue #216 延後回收銷毀資源，避免 device-wide idle；Issue #218 新增即時／持久 mesh 交替提交基準，輸出 CPU submission/frame p50/p95 與幾何資料量估算，但執行檔尚未能在本機政策環境執行，因此沒有宣稱效能提升。Vulkan mesh 沿用 Vulkan 1.1 render pass；dynamic rendering 與 sprite instancing 仍為後續工作。選項、benchmark 使用限制與授權／相容性見 [`rendering-technology-review.md`](rendering-technology-review.md) 與 [GitHub Discussion #81](https://github.com/ArchaonHW/StonePotatoes/discussions/81)。 |
| #11 | physics | [核心切片完成] `Physics2DSystem` 提供固定 tick 半隱式 Euler 線性與角速度／扭矩積分、`Rotation2D` 更新、依 entity ID 排序的空間格候選篩選、最多 16 輪 OBB SAT 接觸解析、靜／動庫侖摩擦、可選 `Restitution2D` 恢復係數，以及固定朝向 swept SAT 與旋轉方盒保守推進 CCD；離散與連續接觸以接觸點和轉動慣量計算角向衝量，旋轉碰撞每對候選最多推進 128 次。另含大型碰撞體 fallback、有限事件預算、候選數與收斂診斷。Issue #198 新增 `PhysicsContactEvent`：每個物理 tick 依 entity ID 排序、每對接觸體最多一筆，含兩個參與者、由 first 指向 second 的法線、接觸點及 swept 標記；事件排入 ECS EventBus，於 `World::Update` 末端分派。`StonePotatoes::Physics` 已匯出至安裝套件；獨立 consumer 驗證固定 tick 力／扭矩、軸對齊與旋轉碰撞、動態對撞、摩擦、恢復係數、重疊修復與離散／swept 接觸事件。Phase 4 核心垂直切片已完成；多點接觸流形、進階初始重疊修復、關節與跨平台 bitwise lockstep 屬後續能力，不阻擋本 issue 關閉。設計見 [`physics-design.md`](physics-design.md) |
| #12 | agent 模組與各 agent 的定位 | 決策見 [`ARCHITECTURE.md`](../ARCHITECTURE.md)「Repository Component Boundaries」及下方第 2 節；目前不建立獨立 `src/agent` 執行期模組 |

### v0.3 文明、網路、工具（Phase 7–10）
| Issue | 主題 |
|---|---|
| #13 | civilization（含 SystemDynamics 移植） | [進行中；經濟、人口、政治、文化、外交與軍事模型增量] `StonePotatoes::Civilization` 匯出 stock-flow `SDModel`、區域庫存生產／消耗／貿易、由發貨區資金限制的運輸成本與按買方餘額比例縮減並結算賣方收入的路線交易價格模型、依庫存相對目標量調整且有價格上下限的月度市場價格模型、單區 logistic 與出生／死亡月模型及普查曲線校準工具、年度 age-cohort 模型、多區人口遷徙模型、結合年齡世代與區域容量的年度遷徙模型，以及可配置特徵與接觸率的區域文化擴散模型與可參數化創新採納與淡化率的文化特徵形成模型（見 [`culture-formation-model.md`](culture-formation-model.md)）、有向外交關係與有限期條約，含雙向付款義務及違約罰則（見 [`diplomacy-model.md`](diplomacy-model.md)）、月度財政預算模型（外部稅基／稅率計稅，支出受國庫餘額限制；模型文件：[`fiscal-budget-model.md`](fiscal-budget-model.md)），政府民心合法性存量模型（服務滿意度、稅負、制度凝聚力的可調加權目標及月度趨近；模型文件：[`political-legitimacy-model.md`](political-legitimacy-model.md)），對預先彙整票數進行確定性相對多數決點票（平手明確回傳候選人集合），並提供選舉／世襲／任命繼任解析、可配置任期時鐘及通用選舉／世襲／任命政府規則；安裝後 consumer 驗證點票、繼任、任期到期、政府規則映射與選民及候選人年齡／公民資格篩選（見 [`plurality-election-model.md`](plurality-election-model.md)）、月度部隊／補給存量與補給不足損耗模型，以及有回合上限的同步齊射、多回合交戰解析及士氣／地形減傷修正（見 [`military-logistics-model.md`](military-logistics-model.md) 與 [`battle-resolution-model.md`](battle-resolution-model.md)）；安裝後 consumer 驗證經濟庫存與資金流、財政預算收入與國庫支出上限、補給短缺導致的部隊損耗、外交關係、條約到期／撤銷、付款義務及違約罰則、logistic 校準參數回復、交戰傷亡上限與士氣／地形修正、價格對短缺／過剩反應、文化同步擴散與文化特徵形成／淡化，以及跨區年齡層遷徙的守恆與容量限制、已知淨遷徙下的區域普查率校準、已知共享率推得淨遷徙；跨品項訂單結算的賣方庫存／買方餘額同比例限額、商品與貨幣守恆，以及貨幣總量發行上限與供給不足銷毀保護。細緻政府分類、其他選舉資格／提名規則與投票流程、外交談判 AI、戰鬥先攻／兵種差異等戰術規則、具語意的文化特徵與多區人口模型對未知遷徙量的聯合校準仍為後續工作；跨品項批次結算與貨幣供給模型文件見 [`market-settlement-model.md`](market-settlement-model.md) 與 [`currency-supply-model.md`](currency-supply-model.md)；模型使用方式見 [`population-models.md`](population-models.md)、[`trade-network-model.md`](trade-network-model.md)、[`market-price-model.md`](market-price-model.md) 與 [`culture-diffusion-model.md`](culture-diffusion-model.md)，SystemDynamics 移植來源已列於 `THIRD_PARTY_NOTICES.md` |
> Age-cohort calibration increment: `CalibrateAgeStructuredPopulation` fits survival and shared fertility scale from consecutive annual, migration-free, uncapped single-region census records; `CalibrateRegionalAgeStructuredPopulationRates` fits shared age rates across regions when net migration is known; `InferRegionalAgeStructuredNetMigration` estimates conservative per-region/per-age net arrivals when shared rates are known. Jointly fitting both rates and migration remains future work because census counts alone do not identify both without additional assumptions or priors.
| #14 | networking / lockstep | [核心切片完成] `StonePotatoes::Networking` 匯出移植的 `LockstepSync`；安裝後 consumer 驗證 input-delay 封包、tick readiness、peer command 與 checksum mismatch。網路傳輸、可靠重送與斷線復原為後續能力，不阻擋本 issue 關閉；來源已列於 `THIRD_PARTY_NOTICES.md` |
| #15 | editor（#10 前置條件已完成） | [核心切片完成] 獨立的開發用 `StonePotatoesEditor` 視窗程式，不併入遊戲執行檔或安裝套件；以 Renderer/ImGui 顯示 ECS entity hierarchy，支援建立、選取、刪除與重新命名 entity，Inspector 顯示 entity index/generation。ECS 二進位場景存檔／啟動載入使用 `--save FILE`、`--scene FILE`；`--frames N` 提供 Xvfb 啟動／關閉 smoke 驗收，`editor_session_unit` 驗證狀態與存檔往返。通用 component reflection、資產瀏覽器與更完整編輯功能另列後續工作，不阻擋本 issue 關閉。 |

Phase 11–13（Modding、雲端、AAA）維持在長期 `ROADMAP.md`，暫不開 issue。

## 2. 各元件的關係（#12 邊界建議）

```
┌──────────────────────── C++（CMake） ────────────────────────┐
│ 引擎核心 src/core, ecs, math, gpu, iqgpu                       │
│   ├─ 遊戲層 src/ai, world, game, civilization, physics …       │
│   ├─ 不保留空的 src/agent target；NPC 行為由 src/ai 負責       │
└──────────────────────────────────────────────────────────────┘
┌──────────────────────── 開發工具（CMake）─────────────────────┐
│ tools/self_developing_agent ── 程式碼分析/生成，不屬於遊戲執行期 │
└──────────────────────────────────────────────────────────────┘
┌──────────────────────── Java（Maven） ────────────────────────┐
│ web3-agent  ── 獨立函式庫 + CLI：錢包、鏈、P2P、LLM            │
│   └─ web3-ide/agent-service 以 Maven 依賴使用                  │
│ web3-ide    ── Spring Cloud 微服務 + Vue 前端                   │
└──────────────────────────────────────────────────────────────┘
```

目前 C++ 與 Java 兩側**沒有任何程式碼或建置相依**，只共用 repo 與 CI。

### 建議採用的決策
1. **`src/agent` vs `src/ai`**：保留 `src/ai` 作為遊戲內 NPC 行為模組；空的 `src/agent` stub target 已移除。未來出現獨立且可測試的長期目標／記憶／規劃 API 時，再以 `src/ai/agent` 或明確的子模組加入。
2. **`tools/self_developing_agent`**：已移出 `StonePotatoes` 遊戲執行檔，提供獨立命令列入口；以 `StonePotatoesSelfDevelopingAgent <development goal>` 執行。它目前會在工作目錄建立 `agent_workspace/`，仍屬實驗工具，不會自動修改引擎原始碼。
3. **web3-agent / web3-ide**：目前留在同一 repo 作為分離產品線，各自維持 Maven/前端建置與 CI。現在沒有 C++ 相依，拆 repo 會增加版本與維護成本；只有在獨立發布、權限或維護者明確分流時再拆。遊戲整合維持 HTTP/gRPC 邊界。
4. **web3-ide 微服務規模**：凍結現有服務骨架，等第二個業務服務出現再擴充。
5. **#8 腳本 API**：v0.1 提供穩定 C++ API；Lua/Python/Rust 綁定尚無具體需求，對應的空 CMake placeholders 已移除，待遊戲切片確認腳本需求後再選一種語言。

## 3. 工程慣例（已在 CI 中落實）
- 每個 PR 需通過：C++ build + ctest、C++ coverage、web3-agent `mvn test`、web3-ide `mvn verify` + 密碼 fail-fast、gitleaks
- 新功能附單元測試（`tests/unit/`）；不接受「回傳假值 + TODO」的實作（呼應 `ROADMAP.md`「No Fake Implementations」）
- 秘密一律由環境變數提供，不得有預設值
