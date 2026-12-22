# Graph Report - Auto_Archive  (2026-12-23)

## Corpus Check
- Corpus is ~14,784 words - fits in a single context window. You may not need a graph.

## Summary
- 326 nodes · 761 edges · 15 communities (10 shown, 5 thin omitted)
- Extraction: 98% EXTRACTED · 2% INFERRED · 0% AMBIGUOUS · INFERRED: 13 edges (avg confidence: 0.87)
- Token cost: 0 input · 0 output

## Community Hubs (Navigation)
- 核心歸檔引擎
- 功能規格與文件
- GDI+ 繪圖渲染
- 視窗訊息與事件
- 鍵盤滑鼠輸入
- Surface 與字型版面
- Widget 控制項結構
- 設定與排程時間
- 色彩主題與版號工具
- GDI+ 生命週期
- 捲動區塊結構
- Icon 資源釋放
- Menu 資源釋放
- 成功狀態圖示
- 應用程式 Logo

## God Nodes (most connected - your core abstractions)
1. `ws` - 45 edges
2. `WndProc()` - 31 edges
3. `Config` - 26 edges
4. `DrawWidget()` - 22 edges
5. `Wg()` - 20 edges
6. `Widget` - 19 edges
7. `Invalidate()` - 19 edges
8. `OnKey()` - 18 edges
9. `Archive()` - 16 edges
10. `Surface` - 16 edges

## Surprising Connections (you probably didn't know these)
- `系統架構文件` --references--> `README: Auto_Archive`  [EXTRACTED]
  docs/ARCHITECTURE.md → README.md
- `系統規格書` --references--> `README: Auto_Archive`  [EXTRACTED]
  docs/SPEC.md → README.md
- `README: Auto_Archive` --references--> `建置、版本與簽章`  [EXTRACTED]
  README.md → docs/build.md
- `README: Auto_Archive` --references--> `build.cmd 建置腳本`  [EXTRACTED]
  README.md → docs/build.md
- `README: Auto_Archive` --references--> `AutoArchive_x64.exe 自動歸檔工具`  [EXTRACTED]
  README.md → docs/SPEC.md

## Import Cycles
- None detected.

## Hyperedges (group relationships)
- **建置、版本與簽章流程** — docs_build_build_cmd, docs_build_genver, docs_build_code_signing [EXTRACTED 1.00]
- **排程觸發歸檔流程** — docs_spec_task_scheduler, docs_spec_cli, docs_spec_autoarchive_xml, docs_spec_archive, docs_spec_logline [EXTRACTED 1.00]
- **實作世代演進** — docs_architecture_gen1_python, docs_changelog_csharp_winforms, docs_changelog_cpp_rewrite [EXTRACTED 1.00]

## Communities (15 total, 5 thin omitted)

### Community 0 - "核心歸檔引擎"
Cohesion: 0.06
Nodes (53): AcpToW(), ApplyAutostart(), ApplyTask(), ApplyTaskNow(), Archive(), BrushPtr, CheckEnvironment(), CheckPathInput() (+45 more)

### Community 1 - "功能規格與文件"
Cohesion: 0.07
Nodes (35): 開發與協作規範指令, 系統架構文件, 第一代 Python + Tkinter 版, GUI 全域狀態與繪製管線, 建置、版本與簽章, build.cmd 建置腳本, 自簽數位簽章 (signtool / make-cert.cmd), genver.cpp 時間戳記版本號 (+27 more)

### Community 2 - "GDI+ 繪圖渲染"
Cohesion: 0.09
Nodes (30): BoxInner(), DrawBars(), DrawTextCmds(), DrawWidget(), FillRound(), Gc(), Mix(), PxRect() (+22 more)

### Community 3 - "視窗訊息與事件"
Cohesion: 0.14
Nodes (28): AppendLog(), Apply(), BuildUi(), Checked(), ClearLog(), Collect(), EditHostProc(), EditSubProc() (+20 more)

### Community 4 - "鍵盤滑鼠輸入"
Cohesion: 0.17
Nodes (26): BeginEdit(), Box(), CopyLog(), EnsureListVisible(), FontHeight(), Geo(), Hit(), Interactive() (+18 more)

### Community 5 - "Surface 與字型版面"
Cohesion: 0.10
Nodes (11): FontPtr, Layout(), MakeFont(), MakeMono(), Surface, bits, bmp, dc (+3 more)

### Community 6 - "Widget 控制項結構"
Cohesion: 0.09
Nodes (23): Widget, checked, enabled, group, id, items, page, r (+15 more)

### Community 7 - "設定與排程時間"
Cohesion: 0.12
Nodes (17): Config, autostart, conflict, deleteDays, deleteOld, dryRun, format, monthDay (+9 more)

### Community 8 - "色彩主題與版號工具"
Cohesion: 0.15
Nodes (8): BtnOf(), PillOf(), Btn, bg, fg, Pill, fg, tint

### Community 10 - "捲動區塊結構"
Cohesion: 0.40
Nodes (5): ScrollBox, ch, cw, sx, sy

## Ambiguous Edges - Review These
- `系統匣駐留` → `系統匣駐留規範（排程啟用時關閉視窗不結束）`  [AMBIGUOUS]
  docs/AGENTS.md · relation: rationale_for

## Knowledge Gaps
- **77 isolated node(s):** `paths`, `format`, `conflict`, `dryRun`, `scanYears` (+72 more)
  These have ≤1 connection - possible missing edges or undocumented components. (Counts symbols only; 124 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **5 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `Config` connect `設定與排程時間` to `核心歸檔引擎`, `GDI+ 繪圖渲染`, `視窗訊息與事件`?**
  _High betweenness centrality (0.074) - this node is a cross-community bridge._
- **What connects `paths`, `format`, `conflict` to the rest of the system?**
  _77 weakly-connected nodes found - possible documentation gaps or missing edges._
- **Should `核心歸檔引擎` be split into smaller, more focused modules?**
  _Cohesion score 0.05860805860805861 - nodes in this community are weakly interconnected._
- **Why does `Surface` connect `Surface 與字型版面` to `核心歸檔引擎`?**
  _High betweenness centrality (0.066) - this node is a cross-community bridge._
- **Should `功能規格與文件` be split into smaller, more focused modules?**
  _Cohesion score 0.06857142857142857 - nodes in this community are weakly interconnected._
- **Why does `WT` connect `Widget 控制項結構` to `核心歸檔引擎`?**
  _High betweenness centrality (0.055) - this node is a cross-community bridge._

### Low-confidence Hints
_AMBIGUOUS edges — the extractor was unsure. Verify before acting on these._

- **What is the exact relationship between `系統匣駐留` and `系統匣駐留規範（排程啟用時關閉視窗不結束）`?**
  _Edge tagged AMBIGUOUS (relation: rationale_for) - confidence is low._