// 本地檔案自動歸檔小程式 (Windows, .NET Framework WinForms, C# 5)
// 無參數 -> GUI；有參數 -> CLI（供工作排程器呼叫，不彈視窗）
// 編譯: build.cmd
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;
using System.Xml.Linq;
using System.Windows.Forms;

class Config
{
    public List<string> Paths = new List<string>();
    public bool ScanYears = false; // 是否也掃描已存在的 YYYY 年份資料夾
    public bool Monthly = false;   // false = 每日, true = 每月
    public int MonthDay = 1;       // 每月第幾日 (1-28)
    public string Format = "nested";   // nested | flat
    public string Conflict = "skip";   // skip | overwrite
    public bool DryRun = false;
    public string Time = "02:00";
    public bool DeleteOld = false;
    public int DeleteDays = 30;
}

class Stats { public int Moved, Skipped, Deleted, Error; }

static class Core
{
    public static readonly string ExePath = Application.ExecutablePath;
    public static readonly string BaseDir = System.IO.Path.GetDirectoryName(Application.ExecutablePath);
    public static readonly string ConfigPath = System.IO.Path.Combine(BaseDir, "AutoArchive.xml");
    public static readonly string LogPath = System.IO.Path.Combine(BaseDir, "archive_history.log");
    public const string TaskName = "AutoArchiveFiles";

    static readonly Regex R1 = new Regex(@"^([0-9]{4})-([0-9]{2})-[0-9]{2}");
    static readonly Regex R2 = new Regex(@"^([0-9]{12,})");
    static readonly Regex R3 = new Regex(@"^([0-9]{4})([0-9]{2})[0-9]{2}(?![0-9])");

    // ---------- 設定 ----------
    public static Config Load()
    {
        Config c = new Config();
        try
        {
            XElement r = XDocument.Load(ConfigPath).Root;
            XElement folders = r.Element("Folders");
            if (folders != null)
                foreach (XElement f in folders.Elements("Folder"))
                    if (f.Value.Trim().Length > 0) c.Paths.Add(f.Value.Trim());
            c.Format = Str(r, "Format", c.Format);
            c.Conflict = Str(r, "Conflict", c.Conflict);
            c.DryRun = Str(r, "DryRun", "false") == "true";
            c.ScanYears = Str(r, "ScanYearFolders", "false") == "true";
            c.Time = Str(r, "Time", c.Time);
            c.Monthly = Str(r, "Schedule", "daily") == "monthly";
            int n;
            if (int.TryParse(Str(r, "MonthDay", "1"), out n)) c.MonthDay = Math.Max(1, Math.Min(28, n));
            c.DeleteOld = Str(r, "DeleteOld", "false") == "true";
            if (int.TryParse(Str(r, "DeleteDays", "30"), out n)) c.DeleteDays = n;
        }
        catch { }
        return c;
    }

    static string Str(XElement r, string name, string def)
    {
        XElement e = r.Element(name);
        return e == null ? def : e.Value.Trim();
    }

    public static bool Save(Config c)
    {
        try
        {
            XElement folders = new XElement("Folders");
            foreach (string p in c.Paths) folders.Add(new XElement("Folder", p));
            XDocument doc = new XDocument(new XDeclaration("1.0", "utf-8", null),
                new XElement("AutoArchive",
                    folders,
                    new XElement("Format", c.Format),
                    new XElement("Conflict", c.Conflict),
                    new XElement("DryRun", c.DryRun ? "true" : "false"),
                    new XElement("ScanYearFolders", c.ScanYears ? "true" : "false"),
                    new XElement("DeleteOld", c.DeleteOld ? "true" : "false"),
                    new XElement("DeleteDays", c.DeleteDays),
                    new XElement("Schedule", c.Monthly ? "monthly" : "daily"),
                    new XElement("MonthDay", c.MonthDay),
                    new XElement("Time", c.Time)));
            doc.Save(ConfigPath);
            return true;
        }
        catch { return false; }
    }

    // ---------- 紀錄 ----------
    public static void Log(string msg, Action<string> emit)
    {
        string line = DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") + " " + msg;
        try { File.AppendAllText(LogPath, line + "\r\n", new UTF8Encoding(false)); }
        catch { }
        if (emit != null) { try { emit(line); } catch { } }
    }

    // ---------- 檔名規則 ----------
    public static bool Classify(string name, out string year, out string month)
    {
        year = month = null;
        Match m = R1.Match(name);
        if (m.Success && ValidMonth(m.Groups[2].Value)) { year = m.Groups[1].Value; month = m.Groups[2].Value; return true; }
        m = R2.Match(name);
        if (m.Success)
        {
            string s = m.Groups[1].Value;
            if (ValidMonth(s.Substring(2, 2))) { year = "20" + s.Substring(0, 2); month = s.Substring(2, 2); return true; }
        }
        m = R3.Match(name);
        if (m.Success && ValidMonth(m.Groups[2].Value)) { year = m.Groups[1].Value; month = m.Groups[2].Value; return true; }
        return false;
    }

    static bool ValidMonth(string mm)
    {
        int n;
        return int.TryParse(mm, NumberStyles.None, CultureInfo.InvariantCulture, out n) && n >= 1 && n <= 12;
    }

    static bool IsTarget(string file)
    {
        string ext = System.IO.Path.GetExtension(file).ToLowerInvariant();
        return (ext == ".log" || ext == ".txt") &&
               !string.Equals(System.IO.Path.GetFileName(file), "archive_history.log",
                   StringComparison.OrdinalIgnoreCase);
    }

    // ---------- 歸檔 ----------
    public static Stats Archive(string root, string fmt, string conflict, bool dry,
                                int deleteDays, bool scanYears, Action<string> emit)
    {
        Stats st = new Stats();
        string tag = dry ? "[試跑] " : "";
        Log("=== 開始歸檔 path=" + root + " format=" + fmt + " conflict=" + conflict +
            " dry=" + dry + " deleteDays=" + deleteDays + " scanYears=" + scanYears + " ===", emit);
        // 來源：根目錄，以及已存在的 YYYY 年份資料夾內「直接放著」的檔案
        List<string> files = new List<string>();
        try
        {
            files.AddRange(Directory.GetFiles(root));
            if (scanYears)
                foreach (string d in Directory.GetDirectories(root))
                    if (Regex.IsMatch(System.IO.Path.GetFileName(d), "^[0-9]{4}$"))
                        files.AddRange(Directory.GetFiles(d));
            files.Sort(StringComparer.OrdinalIgnoreCase);
        }
        catch (Exception e) { st.Error++; Log("錯誤: 無法讀取資料夾: " + e.Message, emit); return st; }

        foreach (string f in files)
        {
            string name = System.IO.Path.GetFileName(f);
            string label = f.Substring(root.Length).TrimStart('\\');
            try
            {
                if (!IsTarget(f)) continue;
                string y, mo;
                if (!Classify(name, out y, out mo))
                {
                    if (name != label) continue;   // 年份資料夾內不符規則者不計、不記
                    st.Skipped++; Log(tag + "略過(不符規則): " + label, emit); continue;
                }
                string rel = fmt == "flat" ? y + "-" + mo : System.IO.Path.Combine(y, mo);
                string destDir = System.IO.Path.Combine(root, rel);
                string dest = System.IO.Path.Combine(destDir, name);
                bool exists = File.Exists(dest);
                if (exists && conflict != "overwrite")
                {
                    st.Skipped++; Log(tag + "略過(同名已存在): " + label, emit); continue;
                }
                if (!dry)
                {
                    Directory.CreateDirectory(destDir);
                    if (exists) File.Delete(dest);
                    File.Move(f, dest);
                }
                st.Moved++;
                Log(tag + "搬移" + (exists ? "(覆蓋)" : "") + ": " + label + " -> " + rel, emit);
            }
            catch (Exception e)  // 檔案被占用等：記錄後繼續
            {
                st.Error++; Log("錯誤: " + label + ": " + e.Message, emit);
            }
        }
        if (deleteDays > 0) Purge(root, deleteDays, dry, st, emit);
        Log("=== 完成 已搬移=" + st.Moved + " 略過=" + st.Skipped + " 已刪除=" + st.Deleted +
            " 錯誤=" + st.Error + " ===", emit);
        return st;
    }

    // 刪除：根目錄與歸檔資料夾內、符合命名規則且修改時間超過 days 日的 .log/.txt
    static void Purge(string root, int days, bool dry, Stats st, Action<string> emit)
    {
        string tag = dry ? "[試跑] " : "";
        DateTime cutoff = DateTime.Now.AddDays(-days);
        List<string> dirs = new List<string>();
        dirs.Add(root);
        try
        {
            foreach (string d in Directory.GetDirectories(root))
            {
                string n = System.IO.Path.GetFileName(d);
                if (Regex.IsMatch(n, "^[0-9]{4}-[0-9]{2}$")) dirs.Add(d);
                else if (Regex.IsMatch(n, "^[0-9]{4}$"))
                    foreach (string s in Directory.GetDirectories(d))
                        if (Regex.IsMatch(System.IO.Path.GetFileName(s), "^[0-9]{2}$")) dirs.Add(s);
            }
        }
        catch (Exception e) { st.Error++; Log("錯誤: 掃描刪除目標失敗: " + e.Message, emit); return; }

        foreach (string d in dirs)
        {
            string[] files;
            try { files = Directory.GetFiles(d); Array.Sort(files, StringComparer.OrdinalIgnoreCase); }
            catch (Exception e) { st.Error++; Log("錯誤: " + d + ": " + e.Message, emit); continue; }
            foreach (string f in files)
            {
                string name = System.IO.Path.GetFileName(f);
                try
                {
                    string y, mo;
                    if (!IsTarget(f) || !Classify(name, out y, out mo)) continue;
                    if (File.GetLastWriteTime(f) >= cutoff) continue;
                    if (!dry) File.Delete(f);
                    st.Deleted++;
                    Log(tag + "刪除(超過" + days + "日): " + f.Substring(root.Length).TrimStart('\\'), emit);
                }
                catch (Exception e) { st.Error++; Log("錯誤: 刪除 " + name + ": " + e.Message, emit); }
            }
        }
    }

    // ---------- 工作排程器 ----------
    static bool RunSchtasks(string args, out string output)
    {
        try
        {
            ProcessStartInfo psi = new ProcessStartInfo("schtasks", args);
            psi.UseShellExecute = false;
            psi.CreateNoWindow = true;
            psi.RedirectStandardOutput = true;
            psi.RedirectStandardError = true;
            Encoding oem = Encoding.GetEncoding(CultureInfo.CurrentCulture.TextInfo.OEMCodePage);
            psi.StandardOutputEncoding = oem;
            psi.StandardErrorEncoding = oem;
            using (Process p = Process.Start(psi))
            {
                string o = p.StandardOutput.ReadToEnd() + p.StandardError.ReadToEnd();
                p.WaitForExit();
                output = o.Trim();
                return p.ExitCode == 0;
            }
        }
        catch (Exception e) { output = e.Message; return false; }
    }

    public static bool Register(List<string> paths, string fmt, string conflict, string hhmm,
                                int deleteDays, bool scanYears, bool monthly, int day, out string output)
    {
        StringBuilder sb = new StringBuilder("\"" + ExePath + "\" --silent");
        foreach (string p in paths) sb.Append(" --path \"" + p.TrimEnd('\\') + "\"");
        sb.Append(" --format " + fmt + " --conflict " + conflict);
        if (deleteDays > 0) sb.Append(" --delete-days " + deleteDays);
        if (scanYears) sb.Append(" --scan-years");
        string cmd = sb.ToString();
        if (cmd.Length > 261)   // schtasks /TR 上限
        {
            output = "排程指令過長 (" + cmd.Length + " > 261 字元)，請減少資料夾數量或縮短路徑";
            return false;
        }
        string sc = monthly ? "/SC MONTHLY /D " + day : "/SC DAILY";
        string args = "/Create /TN " + TaskName + " /TR \"" + cmd.Replace("\"", "\\\"") +
                      "\" " + sc + " /ST " + hhmm + " /F";
        return RunSchtasks(args, out output);
    }

    public static bool Remove(out string output)
    {
        return RunSchtasks("/Delete /TN " + TaskName + " /F", out output);
    }
}

class MainForm : Form
{
    TextBox tbDays, tbTime, tbLog;
    ListBox lbPaths;
    bool lastSaveOk = true;
    NumericUpDown nudDay;
    RadioButton rbNested, rbFlat, rbSkip, rbOver, rbDaily, rbMonthly;
    CheckBox cbDry, cbDel, cbScan;
    Button btnRun;
    Label lbStat;

    public MainForm()
    {
        Text = "檔案自動歸檔";
        ClientSize = new Size(700, 660);
        MinimumSize = new Size(560, 560);
        Font = new Font("Microsoft JhengHei UI", 9f);
        try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch { }
        Config c = Core.Load();

        AddLabel(this, "目標資料夾:", 12, 16);
        lbPaths = new ListBox { Left = 95, Top = 12, Width = 490, Height = 66, HorizontalScrollbar = true };
        lbPaths.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;
        foreach (string p in c.Paths) lbPaths.Items.Add(p);
        Controls.Add(lbPaths);
        Button bBrowse = new Button { Text = "新增資料夾…", Left = 595, Top = 10, Width = 90 };
        bBrowse.Anchor = AnchorStyles.Top | AnchorStyles.Right;
        bBrowse.Click += Browse;
        Controls.Add(bBrowse);
        Button bRemove = new Button { Text = "移除選取", Left = 595, Top = 44, Width = 90 };
        bRemove.Anchor = AnchorStyles.Top | AnchorStyles.Right;
        bRemove.Click += RemovePath;
        Controls.Add(bRemove);

        GroupBox g1 = Group("資料夾結構", 88, 50);
        rbNested = new RadioButton { Text = "兩層 YYYY\\MM（預設）", Left = 12, Top = 20, Width = 200, Checked = c.Format != "flat" };
        rbFlat = new RadioButton { Text = "單層 YYYY-MM", Left = 230, Top = 20, Width = 200, Checked = c.Format == "flat" };
        g1.Controls.Add(rbNested); g1.Controls.Add(rbFlat);

        GroupBox g2 = Group("同名檔案", 144, 50);
        rbSkip = new RadioButton { Text = "略過不處理（預設）", Left = 12, Top = 20, Width = 200, Checked = c.Conflict != "overwrite" };
        rbOver = new RadioButton { Text = "覆蓋同名檔案", Left = 230, Top = 20, Width = 200, Checked = c.Conflict == "overwrite" };
        g2.Controls.Add(rbSkip); g2.Controls.Add(rbOver);

        GroupBox g3 = Group("過期刪除（永久刪除，不進資源回收筒）", 200, 50);
        cbDel = new CheckBox { Text = "刪除修改時間超過", Left = 12, Top = 20, Width = 140, Checked = c.DeleteOld };
        tbDays = new TextBox { Left = 155, Top = 18, Width = 45, Text = c.DeleteDays.ToString() };
        Label l3 = new Label { Text = "日的 .log/.txt（含已歸檔者）", Left = 208, Top = 22, AutoSize = true };
        g3.Controls.Add(cbDel); g3.Controls.Add(tbDays); g3.Controls.Add(l3);
        cbDel.CheckedChanged += delegate
        {
            if (!cbDel.Checked) return;
            if (MessageBox.Show("啟用後，執行時會永久刪除修改時間超過指定日數的 .log/.txt 檔案\r\n" +
                    "（不經資源回收筒，無法復原）。\r\n\r\n確定要啟用過期刪除？", "確認啟用過期刪除",
                    MessageBoxButtons.YesNo, MessageBoxIcon.Warning, MessageBoxDefaultButton.Button2)
                != DialogResult.Yes)
                cbDel.Checked = false;
        };

        cbDry = new CheckBox { Text = "模擬試跑 (Dry Run)", Left = 14, Top = 264, Width = 175, Checked = c.DryRun };
        cbScan = new CheckBox { Text = "也掃描已存在的年份資料夾 (YYYY)", Left = 195, Top = 264, Width = 275, Checked = c.ScanYears };
        Controls.Add(cbScan);
        Button bSave = new Button { Text = "儲存設定", Left = 585, Top = 381, Width = 100, Height = 26 };
        bSave.Anchor = AnchorStyles.Top | AnchorStyles.Right;
        bSave.Click += SaveClick;
        Controls.Add(bSave);
        btnRun = new Button { Text = "開始歸檔", Left = 585, Top = 258, Width = 100, Height = 30 };
        btnRun.Anchor = AnchorStyles.Top | AnchorStyles.Right;
        btnRun.Click += RunClick;
        Controls.Add(cbDry); Controls.Add(btnRun);

        GroupBox g4 = Group("排程", 296, 82);
        rbDaily = new RadioButton { Text = "每日", Left = 12, Top = 20, Width = 60, Checked = !c.Monthly };
        rbMonthly = new RadioButton { Text = "每月第", Left = 80, Top = 20, Width = 70, Checked = c.Monthly };
        nudDay = new NumericUpDown { Left = 152, Top = 18, Width = 50, Minimum = 1, Maximum = 28, Value = c.MonthDay };
        g4.Controls.Add(rbDaily); g4.Controls.Add(rbMonthly); g4.Controls.Add(nudDay);
        g4.Controls.Add(new Label { Text = "日（1~28）", Left = 208, Top = 22, AutoSize = true });
        g4.Controls.Add(new Label { Text = "時間 HH:MM", Left = 12, Top = 54, AutoSize = true });
        tbTime = new TextBox { Left = 100, Top = 50, Width = 60, Text = c.Time };
        Button bAdd = new Button { Text = "註冊排程", Left = 175, Top = 48, Width = 90 };
        Button bDel = new Button { Text = "移除排程", Left = 275, Top = 48, Width = 90 };
        bAdd.Click += AddTask; bDel.Click += DelTask;
        g4.Controls.Add(tbTime); g4.Controls.Add(bAdd); g4.Controls.Add(bDel);

        lbStat = new Label { Left = 14, Top = 386, AutoSize = true, Text = "已搬移: 0   略過: 0   已刪除: 0   錯誤: 0" };
        Controls.Add(lbStat);

        tbLog = new TextBox { Left = 12, Top = 410, Width = 676, Height = 238, Multiline = true,
            ReadOnly = true, ScrollBars = ScrollBars.Both, WordWrap = false, BackColor = Color.White };
        tbLog.Anchor = AnchorStyles.Top | AnchorStyles.Bottom | AnchorStyles.Left | AnchorStyles.Right;
        Controls.Add(tbLog);

        StyleBtn(bBrowse, Color.FromArgb(0, 120, 212));   // 新增：藍
        StyleBtn(bRemove, Color.FromArgb(232, 118, 0));   // 移除資料夾：橘
        StyleBtn(bSave, Color.FromArgb(94, 80, 160));     // 儲存設定：紫
        StyleBtn(btnRun, Color.FromArgb(16, 137, 62));    // 執行：綠
        StyleBtn(bAdd, Color.FromArgb(0, 128, 128));      // 註冊排程：青
        StyleBtn(bDel, Color.FromArgb(196, 43, 28));      // 移除排程：紅

        FormClosing += delegate { Collect(); };
    }

    static void StyleBtn(Button b, Color back)
    {
        b.FlatStyle = FlatStyle.Flat;
        b.FlatAppearance.BorderSize = 0;
        b.BackColor = back;
        b.ForeColor = Color.White;
        b.UseVisualStyleBackColor = false;
        b.Cursor = Cursors.Hand;
    }

    void AddLabel(Control parent, string text, int x, int y)
    {
        parent.Controls.Add(new Label { Text = text, Left = x, Top = y, AutoSize = true });
    }

    GroupBox Group(string text, int top, int height)
    {
        GroupBox g = new GroupBox { Text = text, Left = 12, Top = top, Width = 676, Height = height };
        g.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;
        Controls.Add(g);
        return g;
    }

    Config Collect()
    {
        Config c = new Config();
        foreach (object o in lbPaths.Items) c.Paths.Add(o.ToString());
        c.Monthly = rbMonthly.Checked;
        c.MonthDay = (int)nudDay.Value;
        c.Format = rbFlat.Checked ? "flat" : "nested";
        c.Conflict = rbOver.Checked ? "overwrite" : "skip";
        c.DryRun = cbDry.Checked;
        c.ScanYears = cbScan.Checked;
        c.Time = tbTime.Text.Trim();
        c.DeleteOld = cbDel.Checked;
        int n;
        c.DeleteDays = int.TryParse(tbDays.Text.Trim(), out n) ? n : 0;
        lastSaveOk = Core.Save(c);
        return c;
    }

    bool Valid(Config c)
    {
        if (c.Paths.Count == 0)
        {
            MessageBox.Show("請先新增至少一個目標資料夾", "錯誤", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return false;
        }
        foreach (string p in c.Paths)
            if (!Directory.Exists(p))
            {
                MessageBox.Show("資料夾不存在:\r\n" + p, "錯誤", MessageBoxButtons.OK, MessageBoxIcon.Error);
                return false;
            }
        if (c.DeleteOld && c.DeleteDays < 1)
        {
            MessageBox.Show("刪除天數需為 1 以上的整數", "錯誤", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return false;
        }
        return true;
    }

    void Emit(string line)
    {
        tbLog.AppendText(line + "\r\n");
        Application.DoEvents();
    }

    void Browse(object s, EventArgs e)
    {
        using (FolderBrowserDialog d = new FolderBrowserDialog())
        {
            if (lbPaths.Items.Count > 0 && Directory.Exists(lbPaths.Items[lbPaths.Items.Count - 1].ToString()))
                d.SelectedPath = lbPaths.Items[lbPaths.Items.Count - 1].ToString();
            if (d.ShowDialog(this) == DialogResult.OK)
            {
                string p = d.SelectedPath;
                bool dup = false;
                foreach (object o in lbPaths.Items)
                    if (string.Equals(o.ToString().TrimEnd('\\'), p.TrimEnd('\\'), StringComparison.OrdinalIgnoreCase)) dup = true;
                if (!dup) lbPaths.Items.Add(p);
                Collect();
            }
        }
    }

    void SaveClick(object s, EventArgs e)
    {
        Collect();
        if (lastSaveOk)
            MessageBox.Show("設定已儲存至:\r\n" + Core.ConfigPath, "儲存設定",
                MessageBoxButtons.OK, MessageBoxIcon.Information);
        else
            MessageBox.Show("無法寫入設定檔:\r\n" + Core.ConfigPath + "\r\n請確認資料夾寫入權限。", "儲存設定",
                MessageBoxButtons.OK, MessageBoxIcon.Error);
    }

    void RemovePath(object s, EventArgs e)
    {
        if (lbPaths.SelectedIndex >= 0) { lbPaths.Items.RemoveAt(lbPaths.SelectedIndex); Collect(); }
    }

    void RunClick(object s, EventArgs e)
    {
        Config c = Collect();
        if (!Valid(c)) return;
        int days = c.DeleteOld ? c.DeleteDays : 0;
        if (days > 0 && !c.DryRun &&
            MessageBox.Show("將永久刪除修改時間超過 " + days + " 日的 .log/.txt 檔案（不經資源回收筒，無法復原）。\r\n" +
                "建議先勾選「模擬試跑」確認。\r\n\r\n確定執行？", "確認刪除",
                MessageBoxButtons.YesNo, MessageBoxIcon.Warning) != DialogResult.Yes) return;
        tbLog.Clear();
        btnRun.Enabled = false;
        try
        {
            Stats st = new Stats();
            foreach (string p in c.Paths)
            {
                Stats one = Core.Archive(p, c.Format, c.Conflict, c.DryRun, days, c.ScanYears, Emit);
                st.Moved += one.Moved; st.Skipped += one.Skipped;
                st.Deleted += one.Deleted; st.Error += one.Error;
            }
            lbStat.Text = "已搬移: " + st.Moved + "   略過: " + st.Skipped + "   已刪除: " + st.Deleted +
                          "   錯誤: " + st.Error;
        }
        finally { btnRun.Enabled = true; }
    }

    void AddTask(object s, EventArgs e)
    {
        Config c = Collect();
        if (!Valid(c)) return;
        if (!Regex.IsMatch(c.Time, "^([01][0-9]|2[0-3]):[0-5][0-9]$"))
        {
            MessageBox.Show("時間格式需為 HH:MM（24 小時制）", "錯誤", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return;
        }
        string o;
        bool ok = Core.Register(c.Paths, c.Format, c.Conflict, c.Time, c.DeleteOld ? c.DeleteDays : 0,
                                c.ScanYears, c.Monthly, c.MonthDay, out o);
        Core.Log("排程註冊 " + (ok ? "成功" : "失敗") + " (" +
                 (c.Monthly ? "每月" + c.MonthDay + "日 " : "每日 ") + c.Time + "): " + o, Emit);
        MessageBox.Show(o.Length > 0 ? o : (ok ? "已註冊" : "失敗"), "排程",
            MessageBoxButtons.OK, ok ? MessageBoxIcon.Information : MessageBoxIcon.Error);
    }

    void DelTask(object s, EventArgs e)
    {
        string o;
        bool ok = Core.Remove(out o);
        Core.Log("排程移除 " + (ok ? "成功" : "失敗") + ": " + o, Emit);
        MessageBox.Show(o.Length > 0 ? o : (ok ? "已移除" : "失敗"), "排程",
            MessageBoxButtons.OK, ok ? MessageBoxIcon.Information : MessageBoxIcon.Error);
    }
}

static class Program
{
    [STAThread]
    static int Main(string[] args)
    {
        if (args.Length > 0) return RunCli(args);
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        Application.Run(new MainForm());
        return 0;
    }

    static int RunCli(string[] a)
    {
        List<string> paths = new List<string>();
        string fmt = "nested", conflict = "skip";
        int days = 0;
        bool scan = false;
        try
        {
            for (int i = 0; i < a.Length; i++)
            {
                switch (a[i])
                {
                    case "--path": paths.Add(a[++i]); break;
                    case "--format": fmt = a[++i]; break;
                    case "--conflict": conflict = a[++i]; break;
                    case "--delete-days": days = Math.Max(0, int.Parse(a[++i])); break;
                    case "--scan-years": scan = true; break;
                    case "--silent": break;
                    default: throw new ArgumentException("未知參數: " + a[i]);
                }
            }
            if (fmt != "nested" && fmt != "flat") throw new ArgumentException("--format 需為 nested|flat");
            if (conflict != "skip" && conflict != "overwrite") throw new ArgumentException("--conflict 需為 skip|overwrite");
        }
        catch (Exception e)
        {
            Core.Log("錯誤: 參數無效: " + e.Message, null);
            return 2;
        }
        if (paths.Count == 0)
        {
            Core.Log("錯誤: 缺少 --path", null);
            return 2;
        }
        int rc = 0;
        foreach (string p in paths)   // 逐一處理；某資料夾無效不影響其他
        {
            if (!Directory.Exists(p)) { Core.Log("錯誤: 無效的 --path: " + p, null); rc = Math.Max(rc, 2); continue; }
            Stats st = Core.Archive(p, fmt, conflict, false, days, scan, null);
            if (st.Error > 0) rc = Math.Max(rc, 1);
        }
        return rc;
    }
}
