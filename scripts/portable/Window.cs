using System;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Reflection;
using System.Windows.Forms;

namespace AeroNestPortable {
    internal sealed class PillButton : Button {
        private readonly bool accent;
        private bool hot, down;
        internal PillButton(bool primary) {
            accent = primary;
            SetStyle(ControlStyles.UserPaint | ControlStyles.DoubleBuffer |
                ControlStyles.AllPaintingInWmPaint | ControlStyles.ResizeRedraw, true);
            FlatStyle = FlatStyle.Flat;
            FlatAppearance.BorderSize = 0;
            Cursor = Cursors.Hand;
            UseVisualStyleBackColor = false;
        }
        internal static GraphicsPath Rounded(Rectangle box, int radius) {
            int d = radius * 2;
            var path = new GraphicsPath();
            path.AddArc(box.X, box.Y, d, d, 180, 90);
            path.AddArc(box.Right - d, box.Y, d, d, 270, 90);
            path.AddArc(box.Right - d, box.Bottom - d, d, d, 0, 90);
            path.AddArc(box.X, box.Bottom - d, d, d, 90, 90);
            path.CloseFigure();
            return path;
        }
        protected override void OnMouseEnter(EventArgs e) {base.OnMouseEnter(e); hot = true; Invalidate();}
        protected override void OnMouseLeave(EventArgs e) {base.OnMouseLeave(e); down = hot = false; Invalidate();}
        protected override void OnMouseDown(MouseEventArgs e) {base.OnMouseDown(e); down = true; Invalidate();}
        protected override void OnMouseUp(MouseEventArgs e) {base.OnMouseUp(e); down = false; Invalidate();}
        protected override void OnGotFocus(EventArgs e) {base.OnGotFocus(e); Invalidate();}
        protected override void OnLostFocus(EventArgs e) {base.OnLostFocus(e); Invalidate();}
        protected override void OnPaint(PaintEventArgs e) {
            var g = e.Graphics;
            g.Clear(Parent == null ? BackColor : Parent.BackColor);
            g.SmoothingMode = SmoothingMode.AntiAlias;
            var box = new Rectangle(1, 1, Width - 3, Height - 3);
            Color bg = accent ? (down ? Color.FromArgb(9,80,163) : hot ? Color.FromArgb(16,100,198) : Color.FromArgb(18,110,208))
                              : (down ? Color.FromArgb(221,235,249) : hot ? Color.FromArgb(239,247,255) : Color.White);
            if (!Enabled) bg = Color.FromArgb(233,239,245);
            using (var path = Rounded(box, Math.Max(4, Height / 5)))
            using (var brush = new SolidBrush(bg))
            using (var pen = new Pen(accent && Enabled ? bg : Color.FromArgb(202,216,229), Math.Max(1f, g.DpiX/112f))) {
                g.FillPath(brush, path); g.DrawPath(pen,path);
            }
            var ink = !Enabled ? Color.FromArgb(126,143,161) : accent ? Color.White : Color.FromArgb(36,65,99);
            TextRenderer.DrawText(g, Text, Font, box, ink, TextFormatFlags.HorizontalCenter |
                TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix | TextFormatFlags.SingleLine);
            if (Focused && ShowFocusCues) {
                box.Inflate(-4,-4);
                ControlPaint.DrawFocusRectangle(g,box,ink,bg);
            }
        }
    }

    internal sealed class InstallerWindow : Form {
        private readonly float scale;
        private readonly Font brand, subtitle, body, strong, badge;
        private readonly Bitmap logo;
        private readonly Icon product;
        private readonly TextBox destination = new TextBox();
        private readonly PillButton browse = new PillButton(false);
        private readonly PillButton primary = new PillButton(true);
        private readonly PillButton secondary = new PillButton(false);
        private readonly ToolTip tip = new ToolTip();
        private static readonly Color Ink = Color.FromArgb(18,44,74);
        private static readonly Color Muted = Color.FromArgb(76,98,123);
        private static readonly Color Accent = Color.FromArgb(18,110,208);
        private string target = "";
        private bool busy, ready;
        private int progress;
        private int D(double value) {return (int)Math.Round(value*scale);}
        private Rectangle R(int x,int y,int w,int h) {return new Rectangle(D(x),D(y),D(w),D(h));}
        private Font F(string family,int size,FontStyle style) {
            return new Font(family, size * scale, style, GraphicsUnit.Pixel);
        }
        internal InstallerWindow() {
            AutoScaleMode = AutoScaleMode.None;
            using (var g = Graphics.FromHwnd(IntPtr.Zero)) scale = Math.Max(1f, g.DpiX/96f);
            Text = "AeroNest  ·  便携版";
            FormBorderStyle = FormBorderStyle.FixedSingle;
            MaximizeBox = false;
            StartPosition = FormStartPosition.CenterScreen;
            ClientSize = new Size(D(492),D(312));
            DoubleBuffered = true;
            BackColor = Color.FromArgb(249,251,254);
            brand = F("Segoe UI Semibold", 28, FontStyle.Regular);
            subtitle = F("Microsoft YaHei UI", 13, FontStyle.Regular);
            body = F("Microsoft YaHei UI", 14, FontStyle.Regular);
            strong = F("Microsoft YaHei UI", 14, FontStyle.Bold);
            badge = F("Segoe UI Semibold", 13, FontStyle.Regular);
            Font = body;
            using (var data = Package.Resource("Icon")) {
                product = new Icon(data,128,128);
                // A Windows icon can store PNG-compressed frames even below 256px.
                // Render its decoded HICON rather than treating the frame as a DIB.
                using (var decoded = System.Drawing.Icon.FromHandle(product.Handle))
                    logo = decoded.ToBitmap();
            }
            Icon = product;
            destination.Name = "destination";
            destination.AccessibleName = "保存位置";
            destination.TabIndex = 0;
            destination.ShortcutsEnabled = true;
            destination.BorderStyle = BorderStyle.None;
            destination.Font = body;
            destination.BackColor = Color.White;
            destination.ForeColor = Ink;
            var area = R(29,148,346,39);
            int h = destination.PreferredHeight;
            destination.SetBounds(area.X + D(12),area.Y + (area.Height - h)/2,area.Width - D(24),h);
            destination.Enter += delegate { Invalidate(); };
            destination.Leave += delegate { Invalidate(); };
            destination.TextChanged += delegate {
                if (busy || ready) return;
                target = destination.Text;
                RefreshButtons();
            };
            browse.Text = "更改";
            browse.Font = body;
            browse.Bounds = R(384,147,80,42);
            browse.TabIndex = 1;
            browse.Click += delegate { ChooseDestination(); };
            secondary.Font = body;
            secondary.Bounds = R(206,247,110,42);
            secondary.TabIndex = 3;
            secondary.Click += delegate {
                if (ready) Open(false); else if (!busy) Close();
            };
            primary.Font = strong;
            primary.Bounds = R(324,247,140,42);
            primary.TabIndex = 2;
            primary.Click += delegate {
                if (busy) return;
                if (ready) Open(true);
                else if (String.IsNullOrWhiteSpace(destination.Text)) ChooseDestination();
                else BeginInstall();
            };
            Controls.AddRange(new Control[]{ destination, browse, primary, secondary });
            AcceptButton = primary;
            string parent = Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location);
            // A package on the system drive always asks for an explicit destination.
            if (!String.IsNullOrEmpty(parent) && parent.Length >= 3 && parent[1] == ':' &&
                !parent.StartsWith("C:",StringComparison.OrdinalIgnoreCase))
                destination.Text = Path.Combine(parent, Package.Folder);
            ActiveControl = destination;
            destination.SelectAll();
            RefreshButtons();
        }
        private void RefreshButtons() {
            destination.ReadOnly = busy || ready;
            destination.Visible = browse.Visible = !busy && !ready;
            secondary.Visible = !busy;
            secondary.Text = ready ? "打开文件夹" : "取消";
            primary.Enabled = !busy;
            primary.Text = busy ? ("正在解压  " + progress + "%") : ready ? "启动 AeroNest" :
                String.IsNullOrWhiteSpace(target) ? "选择位置" : "开始解压";
            if (!busy) {
                tip.SetToolTip(this,target);
                tip.SetToolTip(destination,target);
                AccessibleDescription = target;
            }
            Invalidate();
        }
        protected override bool ProcessCmdKey(ref Message msg,Keys keyData) {
            if (destination.Focused && keyData == (Keys.Control | Keys.A)) {
                destination.SelectAll(); return true;
            }
            if (keyData == Keys.Escape && !busy) {Close(); return true;}
            return base.ProcessCmdKey(ref msg,keyData);
        }
        protected override void OnFormClosing(FormClosingEventArgs e) {
            if (busy && e.CloseReason == CloseReason.UserClosing) e.Cancel = true;
            base.OnFormClosing(e);
        }
        protected override void OnMouseDown(MouseEventArgs e) {
            base.OnMouseDown(e);
            if (!busy && !ready && R(29,148,346,39).Contains(e.Location))
                destination.Focus();
        }
        private static string LocalPath(string input) {
            string path = (input ?? "").Trim();
            if (path.Length > 1 && path[0] == '"' && path[path.Length-1] == '"')
                path = path.Substring(1,path.Length-2);
            if (path.Length < 3 || path[1] != ':' || (path[2] != '\\' && path[2] != '/') ||
                !Char.IsLetter(path[0]) || path.Substring(2).Contains(":"))
                throw new IOException("请输入本地磁盘的完整路径，例如 G:\\应用\\AeroNest。");
            foreach (string part in path.Substring(3).Split('\\','/')) {
                if (part.EndsWith(".") || part.EndsWith(" ") || part.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0)
                    throw new IOException("路径包含无效字符，或文件夹名以空格或句号结尾。");
            }
            string full = Path.GetFullPath(path);
            return full.Length > 3 ? full.TrimEnd('\\') : full;
        }
        internal static string ResolveDestination(string input) {
            string path = LocalPath(input);
            // An existing parent behaves like Browse. A typed new folder is
            // used verbatim. Never nest a new copy in an existing install.
            if (Directory.Exists(path) &&
                !String.Equals(Path.GetFileName(path),Package.Folder,StringComparison.OrdinalIgnoreCase) &&
                !File.Exists(Path.Combine(path,"AeroNest.exe")))
                path = Path.Combine(path, Package.Folder);
            return Package.CheckPath(path);
        }
        private void ChooseDestination() {
            using (var dlg = new FolderBrowserDialog()) {
                dlg.Description = "选择保存位置，将在其中创建 " + Package.Folder + " 文件夹";
                try {
                    string path = LocalPath(destination.Text);
                    string parent = Directory.Exists(path) ? path : Path.GetDirectoryName(path);
                    if (Directory.Exists(parent)) dlg.SelectedPath = parent;
                } catch (IOException) {
                    // Partially typed paths must not prevent opening the picker.
                } catch (ArgumentException) { } catch (NotSupportedException) { }
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                var selected = dlg.SelectedPath;
                destination.Text = String.Equals(Path.GetFileName(selected), Package.Folder, StringComparison.OrdinalIgnoreCase) ||
                    File.Exists(Path.Combine(selected,"AeroNest.exe")) ? selected : Path.Combine(selected, Package.Folder);
                destination.Focus();
                destination.Select(destination.TextLength, 0);
                destination.ScrollToCaret();
            }
        }
        private void Notice(string text) {
            MessageBox.Show(this, text, "AeroNest", MessageBoxButtons.OK, MessageBoxIcon.Information);
        }
        private void BeginInstall() {
            if (busy || ready) return;
            string installTarget;
            try {
                installTarget = ResolveDestination(destination.Text);
                if (Directory.Exists(installTarget) || File.Exists(installTarget))
                    throw new IOException("目标已存在，未覆盖任何内容。请换一个文件夹，或从原目录运行 AeroNest.exe。");
            } catch (Exception ex) {
                Notice(ex.Message); destination.Focus(); destination.SelectAll(); return;
            }
            destination.Text = installTarget;
            target = installTarget;
            busy = true; progress = 0; RefreshButtons();
            var task = new BackgroundWorker();
            task.WorkerReportsProgress = true;
            task.DoWork += delegate {
                int last = -1;
                Package.Extract(installTarget,delegate(int pct){
                    if (last != pct) {last = pct; task.ReportProgress(pct);}
                });
            };
            task.ProgressChanged += delegate(object sender,ProgressChangedEventArgs e) {
                progress = e.ProgressPercentage; RefreshButtons();
            };
            task.RunWorkerCompleted += delegate(object sender,RunWorkerCompletedEventArgs e) {
                task.Dispose();
                busy = false;
                ready = e.Error == null;
                RefreshButtons();
                if (ready) primary.Focus();
                else if (e.Error is UnauthorizedAccessException) Notice("此目录不可写，请点“更改”选择你有写入权限的文件夹。");
                else Notice("解压未完成。\n" + e.Error.Message);
            };
            task.RunWorkerAsync();
        }
        private void Open(bool launch) {
            try {
                if (!Directory.Exists(target)) throw new DirectoryNotFoundException("找不到解压目录。");
                if (!launch) {
                    Process.Start(new ProcessStartInfo(target){ UseShellExecute=true, Verb="open" });
                    return;
                }
                var instances = Process.GetProcessesByName("AeroNest");
                foreach (var instance in instances) instance.Dispose();
                if (instances.Length != 0) {
                    Notice("AeroNest 已在运行。请先从原有卡片右键菜单退出，避免两个版本同时整理桌面。");
                    return;
                }
                Package.Verify(target,delegate(int value){});
                string temp = Path.Combine(target,"temp");
                Directory.CreateDirectory(temp);
                var start = new ProcessStartInfo(Path.Combine(target,"AeroNest.exe")) {
                    WorkingDirectory = target, UseShellExecute = false
                };
                start.EnvironmentVariables["TEMP"] = temp;
                start.EnvironmentVariables["TMP"] = temp;
                start.EnvironmentVariables.Remove("QT_PLUGIN_PATH");
                start.EnvironmentVariables.Remove("QT_QPA_PLATFORM_PLUGIN_PATH");
                using (var child = Process.Start(start)) {
                    if (child != null) Close();
                }
            } catch (Exception e) {Notice("打开失败。\n" + e.Message);}
        }
        private static void Label(Graphics g,string text,Font font,Color color,Rectangle area,TextFormatFlags extra) {
            TextRenderer.DrawText(g,text,font,area,color,TextFormatFlags.VerticalCenter |
                TextFormatFlags.SingleLine | TextFormatFlags.NoPrefix | TextFormatFlags.NoPadding | extra);
        }
        protected override void OnPaint(PaintEventArgs e) {
            base.OnPaint(e);
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            var top = R(0,0,492,100);
            using (var brush = new LinearGradientBrush(top,Color.FromArgb(222,241,255),Color.FromArgb(235,246,251),13f))
                g.FillRectangle(brush,top);
            using (var edge = new Pen(Color.FromArgb(215,229,241),scale)) g.DrawLine(edge,D(0),D(100),D(492),D(100));
            g.DrawImage(logo,R(25,18,64,64));
            Label(g,"AeroNest",brand,Ink,R(102,16,225,40),0);
            Label(g,"桌面卡片   ·   Windows 11 x64",subtitle,Muted,R(104,54,264,26),0);
            var tag = R(388,35,74,30);
            using (var shape=PillButton.Rounded(tag,D(15)))
            using (var fill=new SolidBrush(Color.FromArgb(212,255,255,255))) g.FillPath(fill,shape);
            Label(g,"v"+Package.Version,badge,Color.FromArgb(33,94,145),tag,TextFormatFlags.HorizontalCenter);
            Label(g,ready ? "已解压，可以使用了" : busy ? (progress<82 ? "正在准备程序文件" : "正在校验文件") : "保存位置",
                strong,Ink,R(30,114,310,28),0);
            Label(g,ready ? "校验通过" : "约 68 MB",subtitle,ready?Color.FromArgb(14,124,91):Muted,R(345,114,116,28),TextFormatFlags.Right);
            var field = R(29,148,busy||ready?433:346,39);
            bool focused = !busy && !ready && destination.Focused;
            using (var shape=PillButton.Rounded(field,D(8)))
            using (var pen=new Pen(focused ? Accent : Color.FromArgb(204,220,235),focused ? 1.5f*scale : scale)) {
                g.FillPath(Brushes.White,shape);g.DrawPath(pen,shape);
            }
            field.Inflate(-D(12),0);
            if (busy || ready) Label(g,target,subtitle,Ink,field,TextFormatFlags.PathEllipsis);
            if (busy) {
                var track=R(30,209,431,4);
                using (var line=new SolidBrush(Color.FromArgb(217,231,244))) g.FillRectangle(line,track);
                track.Width = Math.Max(D(2), (int)(track.Width*progress/100.0));
                using (var color=new SolidBrush(Accent)) g.FillRectangle(color,track);
            } else {
                Label(g,ready ? "以后从此文件夹打开 AeroNest.exe 即可。" : "输入新路径，或在已有目录内创建 " + Package.Folder + "。",
                    subtitle,Muted,R(30,195,432,28),0);
            }
        }
        protected override void Dispose(bool disposing) {
            if (disposing) {
                tip.Dispose(); logo.Dispose(); product.Dispose();
                brand.Dispose(); subtitle.Dispose(); body.Dispose(); strong.Dispose(); badge.Dispose();
            }
            base.Dispose(disposing);
        }
    }
}
