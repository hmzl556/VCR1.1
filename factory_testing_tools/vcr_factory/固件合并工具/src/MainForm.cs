using System;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Windows.Forms;
using PushButtonState = System.Windows.Forms.VisualStyles.PushButtonState;

namespace VcrHexMerge
{
    public sealed class MainForm : Form
    {
        private const string UiFontFamily = "Microsoft YaHei UI";
        private static readonly Color PassColor = Color.FromArgb(202, 239, 211);
        private static readonly Color FailColor = Color.FromArgb(255, 213, 213);
        private const string ToolTitle = "VCR固件合并工具";
        private const string MergeActionText = "合并并生成 HEX + BIN";

        private TextBox _bootBox;
        private TextBox _appBox;
        private TextBox _outBox;
        private TextBox _binBox;
        private TextBox _logBox;
        private Button _bootBrowse;
        private Button _appBrowse;
        private Button _outBrowse;
        private Button _binBrowse;
        private Button _mergeButton;
        private Button _clearButton;
        private Button _openFolderButton;
        private Button _copyHashButton;
        private Label _bootStatus;
        private Label _appStatus;
        private StatusIndicator _resultIndicator;
        private Label _statusBar;
        private Label _shaLabel;
        private ListView _detailsList;
        private ToolTip _toolTip;

        private bool _updating;
        private bool _busy;
        private bool _bootValid;
        private bool _appValid;
        private bool _binPathEdited;
        private string _projectRoot;
        private string _lastOutputPath;
        private string _lastBinOutputPath;
        private string _lastSha;
        private string _appVersion;

        public MainForm()
        {
            InitializeComponent();
        }

        private void InitializeComponent()
        {
            Text = ToolTitle + "(" + BuildInfo.Timestamp + ")";
            Size = new Size(1080, 800);
            MinimumSize = new Size(980, 740);
            StartPosition = FormStartPosition.CenterScreen;
            Font = new Font(UiFontFamily, 10F, FontStyle.Regular, GraphicsUnit.Point);
            BackColor = Color.White;
            AutoScaleDimensions = new SizeF(96F, 96F);
            AutoScaleMode = AutoScaleMode.Dpi;
            try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch { }

            _toolTip = new ToolTip();
            _toolTip.AutoPopDelay = 10000;
            _toolTip.InitialDelay = 400;

            TableLayoutPanel root = new TableLayoutPanel();
            root.Dock = DockStyle.Fill;
            root.ColumnCount = 1;
            root.RowCount = 6;
            root.Padding = new Padding(10);
            root.BackColor = Color.White;
            root.RowStyles.Add(new RowStyle(SizeType.Absolute, 166F));
            root.RowStyles.Add(new RowStyle(SizeType.Absolute, 108F));
            root.RowStyles.Add(new RowStyle(SizeType.Absolute, 50F));
            root.RowStyles.Add(new RowStyle(SizeType.Absolute, 256F));
            root.RowStyles.Add(new RowStyle(SizeType.Percent, 100F));
            root.RowStyles.Add(new RowStyle(SizeType.Absolute, 25F));

            root.Controls.Add(BuildInputGroup(), 0, 0);
            root.Controls.Add(BuildOutputGroup(), 0, 1);
            root.Controls.Add(BuildActionPanel(), 0, 2);
            root.Controls.Add(BuildResultGroup(), 0, 3);
            root.Controls.Add(BuildLogGroup(), 0, 4);
            root.Controls.Add(BuildStatusBar(), 0, 5);
            Controls.Add(root);

            LoadDefaults();
        }

        private Control BuildStatusBar()
        {
            _statusBar = new Label();
            _statusBar.Dock = DockStyle.Fill;
            _statusBar.TextAlign = ContentAlignment.MiddleLeft;
            _statusBar.AutoEllipsis = true;
            _statusBar.Margin = new Padding(0);
            _statusBar.Text = "就绪";
            return _statusBar;
        }

        private Control BuildInputGroup()
        {
            GroupBox group = CreateGroupBox("1. 选择两个镜像文件");
            TableLayoutPanel grid = new TableLayoutPanel();
            grid.Dock = DockStyle.Fill;
            grid.ColumnCount = 3;
            grid.RowCount = 5;
            grid.Padding = new Padding(8, 3, 8, 4);
            grid.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 126F));
            grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100F));
            grid.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 96F));
            grid.RowStyles.Add(new RowStyle(SizeType.Absolute, 32F));
            grid.RowStyles.Add(new RowStyle(SizeType.Absolute, 23F));
            grid.RowStyles.Add(new RowStyle(SizeType.Absolute, 32F));
            grid.RowStyles.Add(new RowStyle(SizeType.Absolute, 23F));
            grid.RowStyles.Add(new RowStyle(SizeType.Percent, 100F));

            Label bootLabel = CreateFieldLabel("Bootloader");
            _bootBox = CreatePathBox();
            _bootBrowse = CreateSmallButton("浏览…", 92, 30);
            _bootBrowse.Dock = DockStyle.Fill;
            _bootBrowse.Margin = new Padding(0, 2, 0, 2);
            _bootStatus = CreateStatusLabel();

            Label appLabel = CreateFieldLabel("用户程序 APP1");
            _appBox = CreatePathBox();
            _appBrowse = CreateSmallButton("浏览…", 92, 30);
            _appBrowse.Dock = DockStyle.Fill;
            _appBrowse.Margin = new Padding(0, 2, 0, 2);
            _appStatus = CreateStatusLabel();

            Label hint = new Label();
            hint.Text = "支持把 HEX 文件拖到对应输入框；选择后立即校验格式、地址范围与重叠情况。";
            hint.ForeColor = SystemColors.GrayText;
            hint.Font = new Font(UiFontFamily, 9F, FontStyle.Regular, GraphicsUnit.Point);
            hint.Dock = DockStyle.Fill;
            hint.TextAlign = ContentAlignment.MiddleLeft;
            hint.AutoEllipsis = true;
            hint.Margin = new Padding(2, 0, 0, 0);

            grid.Controls.Add(bootLabel, 0, 0);
            grid.Controls.Add(_bootBox, 1, 0);
            grid.Controls.Add(_bootBrowse, 2, 0);
            grid.Controls.Add(_bootStatus, 1, 1);
            grid.SetColumnSpan(_bootStatus, 2);
            grid.Controls.Add(appLabel, 0, 2);
            grid.Controls.Add(_appBox, 1, 2);
            grid.Controls.Add(_appBrowse, 2, 2);
            grid.Controls.Add(_appStatus, 1, 3);
            grid.SetColumnSpan(_appStatus, 2);
            grid.Controls.Add(hint, 0, 4);
            grid.SetColumnSpan(hint, 3);
            group.Controls.Add(grid);

            _bootBrowse.Click += delegate { BrowseInput(true); };
            _appBrowse.Click += delegate { BrowseInput(false); };
            _bootBox.TextChanged += delegate { if (!_updating) ValidateBootInput(); };
            _appBox.TextChanged += delegate { if (!_updating) ValidateAppInput(); };
            _bootBox.AllowDrop = true;
            _appBox.AllowDrop = true;
            _bootBox.DragEnter += PathBoxDragEnter;
            _appBox.DragEnter += PathBoxDragEnter;
            _bootBox.DragDrop += InputBoxDragDrop;
            _appBox.DragDrop += InputBoxDragDrop;
            return group;
        }

        private Control BuildOutputGroup()
        {
            GroupBox group = CreateGroupBox("2. 输出文件");
            TableLayoutPanel grid = new TableLayoutPanel();
            grid.Dock = DockStyle.Fill;
            grid.ColumnCount = 3;
            grid.RowCount = 2;
            grid.Padding = new Padding(8, 3, 8, 4);
            grid.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 126F));
            grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100F));
            grid.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 96F));
            grid.RowStyles.Add(new RowStyle(SizeType.Absolute, 32F));
            grid.RowStyles.Add(new RowStyle(SizeType.Absolute, 32F));

            Label label = CreateFieldLabel("合并后的 HEX");
            _outBox = CreatePathBox();
            _outBrowse = CreateSmallButton("另存为…", 92, 30);
            _outBrowse.Dock = DockStyle.Fill;
            _outBrowse.Margin = new Padding(0, 2, 0, 2);
            Label binLabel = CreateFieldLabel("合并后的 BIN");
            _binBox = CreatePathBox();
            _binBrowse = CreateSmallButton("另存为…", 92, 30);
            _binBrowse.Dock = DockStyle.Fill;
            _binBrowse.Margin = new Padding(0, 2, 0, 2);

            grid.Controls.Add(label, 0, 0);
            grid.Controls.Add(_outBox, 1, 0);
            grid.Controls.Add(_outBrowse, 2, 0);
            grid.Controls.Add(binLabel, 0, 1);
            grid.Controls.Add(_binBox, 1, 1);
            grid.Controls.Add(_binBrowse, 2, 1);
            group.Controls.Add(grid);

            _outBrowse.Click += delegate { BrowseOutput(); };
            _binBrowse.Click += delegate { BrowseBinOutput(); };
            _outBox.TextChanged += delegate
            {
                if (!_updating && !_binPathEdited && _binBox != null)
                {
                    _updating = true;
                    try { _binBox.Text = DeriveBinPath(_outBox.Text); }
                    finally { _updating = false; }
                }
                UpdateMergeButton();
            };
            _binBox.TextChanged += delegate
            {
                if (!_updating) _binPathEdited = true;
                UpdateMergeButton();
            };
            return group;
        }

        private Control BuildActionPanel()
        {
            Panel panel = new Panel();
            panel.Dock = DockStyle.Fill;
            panel.Margin = new Padding(0, 0, 0, 6);
            panel.BackColor = Color.White;

            _mergeButton = new Button();
            _mergeButton.Text = MergeActionText;
            _mergeButton.Size = new Size(210, 34);
            _mergeButton.UseVisualStyleBackColor = true;
            _mergeButton.Click += delegate { MergeNow(); };

            _clearButton = CreateSmallButton("清空", 88, 34);
            _clearButton.Click += delegate { ClearInputs(); };

            panel.Controls.Add(_mergeButton);
            panel.Controls.Add(_clearButton);
            panel.Resize += delegate
            {
                int totalWidth = _mergeButton.Width + 12 + _clearButton.Width;
                int left = Math.Max(0, (panel.ClientSize.Width - totalWidth) / 2);
                int top = Math.Max(0, (panel.ClientSize.Height - _mergeButton.Height) / 2);
                _mergeButton.Location = new Point(left, top);
                _clearButton.Location = new Point(left + _mergeButton.Width + 12, top);
            };
            return panel;
        }

        private Control BuildResultGroup()
        {
            GroupBox group = CreateGroupBox("3. 合并结果");
            TableLayoutPanel grid = new TableLayoutPanel();
            grid.Dock = DockStyle.Fill;
            grid.ColumnCount = 1;
            grid.RowCount = 4;
            grid.Padding = new Padding(8, 3, 8, 6);
            grid.RowStyles.Add(new RowStyle(SizeType.Absolute, 34F));
            grid.RowStyles.Add(new RowStyle(SizeType.Absolute, 104F));
            grid.RowStyles.Add(new RowStyle(SizeType.Absolute, 25F));
            grid.RowStyles.Add(new RowStyle(SizeType.Percent, 100F));

            FlowLayoutPanel top = new FlowLayoutPanel();
            top.Dock = DockStyle.Fill;
            top.FlowDirection = FlowDirection.LeftToRight;
            top.WrapContents = false;
            top.BackColor = Color.White;
            top.Margin = new Padding(0);

            _openFolderButton = CreateSmallButton("打开所在文件夹", 132, 28);
            _openFolderButton.Margin = new Padding(0, 1, 8, 0);
            _openFolderButton.Enabled = false;
            _openFolderButton.Click += delegate { OpenOutputFolder(); };

            _copyHashButton = CreateSmallButton("复制 HEX SHA256", 154, 28);
            _copyHashButton.Margin = new Padding(0, 1, 0, 0);
            _copyHashButton.Enabled = false;
            _copyHashButton.Click += delegate { CopyHash(); };

            _resultIndicator = new StatusIndicator();
            _resultIndicator.Text = "未合并";
            _resultIndicator.Size = new Size(96, 28);
            _resultIndicator.Font = new Font(UiFontFamily, 10F, FontStyle.Regular, GraphicsUnit.Point);
            _resultIndicator.ForeColor = SystemColors.ControlText;
            _resultIndicator.BackColor = Color.White;
            _resultIndicator.Margin = new Padding(8, 1, 0, 0);

            top.Controls.Add(_openFolderButton);
            top.Controls.Add(_copyHashButton);
            top.Controls.Add(_resultIndicator);

            _detailsList = new ListView();
            _detailsList.Dock = DockStyle.Fill;
            _detailsList.View = View.Details;
            _detailsList.FullRowSelect = true;
            _detailsList.GridLines = true;
            _detailsList.HeaderStyle = ColumnHeaderStyle.Nonclickable;
            _detailsList.HideSelection = false;
            _detailsList.MultiSelect = false;
            _detailsList.Font = new Font(UiFontFamily, 10F, FontStyle.Regular, GraphicsUnit.Point);
            _detailsList.Columns.Add("区域", 150);
            _detailsList.Columns.Add("烧录地址范围", 250);
            _detailsList.Columns.Add("数据大小", 195);
            _detailsList.Columns.Add("结果", 360);
            _detailsList.Resize += delegate
            {
                int width = Math.Max(220, _detailsList.ClientSize.Width - 150 - 250 - 195 - 4);
                _detailsList.Columns[3].Width = width;
            };

            _shaLabel = new Label();
            _shaLabel.Text = "HEX SHA256：—";
            _shaLabel.Dock = DockStyle.Fill;
            _shaLabel.AutoEllipsis = true;
            _shaLabel.TextAlign = ContentAlignment.MiddleLeft;
            _shaLabel.Font = new Font("Consolas", 9F, FontStyle.Regular, GraphicsUnit.Point);
            _shaLabel.ForeColor = SystemColors.GrayText;
            _shaLabel.Margin = new Padding(0);

            Label hint = new Label();
            hint.Text = "工厂烧录：在烧录工具中选择此 HEX，执行一次「全片擦除 + 编程 + 校验」。\r\n"
                + "认证密钥（0x0107D000）等设备数据请在本次烧录后由产测写入。";
            hint.AutoSize = false;
            hint.Dock = DockStyle.Fill;
            hint.ForeColor = SystemColors.GrayText;
            hint.Font = new Font(UiFontFamily, 9F, FontStyle.Regular, GraphicsUnit.Point);
            hint.Margin = new Padding(0);
            hint.Padding = new Padding(0, 4, 0, 0);

            grid.Controls.Add(top, 0, 0);
            grid.Controls.Add(_detailsList, 0, 1);
            grid.Controls.Add(_shaLabel, 0, 2);
            grid.Controls.Add(hint, 0, 3);
            group.Controls.Add(grid);
            return group;
        }

        private Control BuildLogGroup()
        {
            GroupBox group = CreateGroupBox("运行日志");
            _logBox = new TextBox();
            _logBox.Multiline = true;
            _logBox.ReadOnly = true;
            _logBox.Dock = DockStyle.Fill;
            _logBox.ScrollBars = ScrollBars.Vertical;
            _logBox.WordWrap = false;
            _logBox.BackColor = SystemColors.Window;
            _logBox.BorderStyle = BorderStyle.FixedSingle;
            _logBox.Font = new Font("Consolas", 9F, FontStyle.Regular, GraphicsUnit.Point);
            group.Padding = new Padding(8, 4, 8, 8);
            group.Controls.Add(_logBox);
            return group;
        }

        private GroupBox CreateGroupBox(string text)
        {
            GroupBox group = new GroupBox();
            group.Text = text;
            group.Dock = DockStyle.Fill;
            group.Margin = new Padding(0, 0, 0, 8);
            group.BackColor = Color.White;
            return group;
        }

        private Label CreateFieldLabel(string text)
        {
            Label label = new Label();
            label.Text = text;
            label.Dock = DockStyle.Fill;
            label.TextAlign = ContentAlignment.MiddleLeft;
            label.AutoEllipsis = true;
            label.Margin = new Padding(0);
            return label;
        }

        private TextBox CreatePathBox()
        {
            TextBox box = new TextBox();
            box.Dock = DockStyle.Fill;
            box.Font = new Font(UiFontFamily, 10F, FontStyle.Regular, GraphicsUnit.Point);
            box.BorderStyle = BorderStyle.FixedSingle;
            box.Margin = new Padding(0, 3, 8, 3);
            return box;
        }

        private Button CreateSmallButton(string text, int width, int height)
        {
            Button button = new Button();
            button.Text = text;
            button.Size = new Size(width, height);
            button.UseVisualStyleBackColor = true;
            button.Margin = new Padding(0);
            return button;
        }

        private Label CreateStatusLabel()
        {
            Label label = new Label();
            label.Text = "未选择文件";
            label.Dock = DockStyle.Fill;
            label.TextAlign = ContentAlignment.MiddleLeft;
            label.AutoEllipsis = true;
            label.ForeColor = SystemColors.GrayText;
            label.BackColor = Color.White;
            label.Padding = new Padding(2, 0, 0, 0);
            label.Margin = new Padding(0);
            return label;
        }

        private void LoadDefaults()
        {
            _updating = true;
            string baseDirectory = AppDomain.CurrentDomain.BaseDirectory;
            _projectRoot = FindProjectRoot(baseDirectory);

            string bootPath = null;
            string appPath = null;
            string outPath = null;

            if (_projectRoot != null)
            {
                bootPath = Path.Combine(_projectRoot, "引导程序-bootloader-新", "prj", "Objects", "boot.hex");
                appPath = Path.Combine(_projectRoot, "bleuart", "prj", "Objects", "ble.hex");
                outPath = Path.Combine(_projectRoot, "artifacts", "factory", "VCR1_factory_220K.hex");
            }
            else
            {
                string localBoot = Path.Combine(baseDirectory, "boot.hex");
                string localApp = Path.Combine(baseDirectory, "ble.hex");
                if (File.Exists(localBoot)) bootPath = localBoot;
                if (File.Exists(localApp)) appPath = localApp;
                outPath = Path.Combine(baseDirectory, "VCR1_factory_220K.hex");
            }

            if (!string.IsNullOrEmpty(bootPath)) _bootBox.Text = bootPath;
            if (!string.IsNullOrEmpty(appPath)) _appBox.Text = appPath;
            if (!string.IsNullOrEmpty(outPath))
            {
                _outBox.Text = outPath;
                _binBox.Text = DeriveBinPath(outPath);
                _binPathEdited = false;
            }
            _updating = false;

            ValidateBootInput();
            ValidateAppInput();
            UpdateMergeButton();
            _statusBar.Text = "就绪";
            AppendLog("就绪，请选择 Bootloader 和 APP1 HEX 文件。");
        }

        private static string DeriveBinPath(string hexPath)
        {
            string trimmed = (hexPath ?? string.Empty).Trim();
            if (trimmed.Length == 0) return string.Empty;
            try { return Path.ChangeExtension(trimmed, ".bin"); }
            catch (ArgumentException) { return trimmed + ".bin"; }
        }

        private static string FindProjectRoot(string startDirectory)
        {
            try
            {
                string directory = Path.GetFullPath(startDirectory);
                for (int i = 0; i < 6; i++)
                {
                    if (Directory.Exists(Path.Combine(directory, "bleuart"))
                        && Directory.Exists(Path.Combine(directory, "引导程序-bootloader-新")))
                        return directory;
                    DirectoryInfo parent = Directory.GetParent(directory);
                    if (parent == null) break;
                    directory = parent.FullName;
                }
            }
            catch
            {
            }
            return null;
        }

        private void BrowseInput(bool boot)
        {
            TextBox box = boot ? _bootBox : _appBox;
            using (OpenFileDialog dialog = new OpenFileDialog())
            {
                dialog.Title = boot ? "选择 Bootloader HEX 文件" : "选择 APP1 HEX 文件";
                dialog.Filter = "Intel HEX 文件 (*.hex)|*.hex|所有文件 (*.*)|*.*";
                dialog.CheckFileExists = true;
                dialog.Multiselect = false;
                dialog.RestoreDirectory = true;

                string current = box.Text.Trim();
                if (File.Exists(current))
                {
                    dialog.FileName = current;
                }
                else if (!string.IsNullOrEmpty(_projectRoot))
                {
                    string directory = boot
                        ? Path.Combine(_projectRoot, "引导程序-bootloader-新", "prj", "Objects")
                        : Path.Combine(_projectRoot, "bleuart", "prj", "Objects");
                    if (Directory.Exists(directory)) dialog.InitialDirectory = directory;
                }
                if (dialog.ShowDialog(this) == DialogResult.OK) box.Text = dialog.FileName;
            }
        }

        private void BrowseOutput()
        {
            using (SaveFileDialog dialog = new SaveFileDialog())
            {
                dialog.Title = "选择合并 HEX 的输出位置";
                dialog.Filter = "Intel HEX 文件 (*.hex)|*.hex";
                dialog.DefaultExt = "hex";
                dialog.AddExtension = true;
                dialog.OverwritePrompt = true;
                dialog.RestoreDirectory = true;

                string current = _outBox.Text.Trim();
                if (current.Length > 0)
                {
                    try
                    {
                        string directory = Path.GetDirectoryName(current);
                        if (!string.IsNullOrEmpty(directory) && Directory.Exists(directory))
                            dialog.InitialDirectory = directory;
                        string fileName = Path.GetFileName(current);
                        if (!string.IsNullOrEmpty(fileName)) dialog.FileName = fileName;
                    }
                    catch
                    {
                    }
                }
                if (dialog.ShowDialog(this) == DialogResult.OK)
                {
                    string newPath = dialog.FileName;
                    string newBinPath = DeriveBinPath(newPath);
                    _updating = true;
                    try
                    {
                        _outBox.Text = newPath;
                        _binBox.Text = newBinPath;
                    }
                    finally { _updating = false; }
                    _binPathEdited = false;
                    SaveExistingResultAs(newPath, newBinPath);
                }
            }
        }

        private void BrowseBinOutput()
        {
            using (SaveFileDialog dialog = new SaveFileDialog())
            {
                dialog.Title = "选择合并 BIN 的输出位置";
                dialog.Filter = "二进制镜像 (*.bin)|*.bin";
                dialog.DefaultExt = "bin";
                dialog.AddExtension = true;
                dialog.OverwritePrompt = true;
                dialog.RestoreDirectory = true;

                string current = _binBox.Text.Trim();
                if (current.Length > 0)
                {
                    try
                    {
                        string directory = Path.GetDirectoryName(current);
                        if (!string.IsNullOrEmpty(directory) && Directory.Exists(directory))
                            dialog.InitialDirectory = directory;
                        string fileName = Path.GetFileName(current);
                        if (!string.IsNullOrEmpty(fileName)) dialog.FileName = fileName;
                    }
                    catch
                    {
                    }
                }
                if (dialog.ShowDialog(this) == DialogResult.OK)
                {
                    string newPath = dialog.FileName;
                    _updating = true;
                    try { _binBox.Text = newPath; }
                    finally { _updating = false; }
                    _binPathEdited = true;
                    SaveExistingBinAs(newPath);
                }
            }
        }

        private void SaveExistingResultAs(string newHexPath, string newBinPath)
        {
            if (string.IsNullOrEmpty(_lastOutputPath) || !File.Exists(_lastOutputPath))
            {
                AppendLog("已选择输出位置，请点击「" + MergeActionText + "」。");
                return;
            }

            try
            {
                string hexSource = Path.GetFullPath(_lastOutputPath);
                string hexDestination = Path.GetFullPath(newHexPath);
                if (!string.Equals(hexSource, hexDestination, StringComparison.OrdinalIgnoreCase))
                    File.Copy(hexSource, hexDestination, true);
                _lastOutputPath = hexDestination;
                AppendLog("已另存为 HEX：" + hexDestination);

                if (!string.IsNullOrEmpty(_lastBinOutputPath) && File.Exists(_lastBinOutputPath))
                {
                    string binSource = Path.GetFullPath(_lastBinOutputPath);
                    string binDestination = Path.GetFullPath(newBinPath);
                    if (!string.Equals(binSource, binDestination, StringComparison.OrdinalIgnoreCase))
                        File.Copy(binSource, binDestination, true);
                    _lastBinOutputPath = binDestination;
                    AppendLog("已另存为 BIN：" + binDestination);
                }
                _openFolderButton.Enabled = true;
                _statusBar.Text = "已另存为：" + hexDestination;
            }
            catch (Exception ex)
            {
                AppendLog("另存为失败：" + ex.Message);
                _statusBar.Text = "另存为失败：" + ex.Message;
                MessageBox.Show(this, "另存为失败：\r\n" + ex.Message, Text,
                    MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }

        private void SaveExistingBinAs(string newBinPath)
        {
            if (string.IsNullOrEmpty(_lastBinOutputPath) || !File.Exists(_lastBinOutputPath))
            {
                AppendLog("已选择 BIN 输出位置，请点击「" + MergeActionText + "」。");
                return;
            }
            try
            {
                string source = Path.GetFullPath(_lastBinOutputPath);
                string destination = Path.GetFullPath(newBinPath);
                if (!string.Equals(source, destination, StringComparison.OrdinalIgnoreCase))
                    File.Copy(source, destination, true);
                _lastBinOutputPath = destination;
                _statusBar.Text = "已另存为：" + destination;
                AppendLog("已另存为 BIN：" + destination);
            }
            catch (Exception ex)
            {
                AppendLog("BIN 另存为失败：" + ex.Message);
                _statusBar.Text = "另存为失败：" + ex.Message;
                MessageBox.Show(this, "另存为失败：\r\n" + ex.Message, Text,
                    MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }

        private void PathBoxDragEnter(object sender, DragEventArgs e)
        {
            if (e.Data != null && e.Data.GetDataPresent(DataFormats.FileDrop))
            {
                string[] files = e.Data.GetData(DataFormats.FileDrop) as string[];
                if (files != null && files.Length > 0
                    && files[0].EndsWith(".hex", StringComparison.OrdinalIgnoreCase))
                {
                    e.Effect = DragDropEffects.Copy;
                    return;
                }
            }
            e.Effect = DragDropEffects.None;
        }

        private void InputBoxDragDrop(object sender, DragEventArgs e)
        {
            if (e.Data == null || !e.Data.GetDataPresent(DataFormats.FileDrop)) return;
            string[] files = e.Data.GetData(DataFormats.FileDrop) as string[];
            if (files == null || files.Length == 0) return;
            TextBox box = sender as TextBox;
            if (box != null) box.Text = files[0];
        }

        private bool ValidateBootInput()
        {
            string version;
            _bootValid = ValidateImage(_bootBox.Text, true, _bootStatus, out version);
            UpdateMergeButton();
            return _bootValid;
        }

        private bool ValidateAppInput()
        {
            string version;
            _appValid = ValidateImage(_appBox.Text, false, _appStatus, out version);
            _appVersion = _appValid ? version : null;
            UpdateMergeButton();
            return _appValid;
        }

        private bool ValidateImage(string path, bool boot, Label status, out string version)
        {
            version = null;
            string trimmed = (path ?? string.Empty).Trim();
            if (trimmed.Length == 0)
            {
                SetStatus(status, 0, "未选择");
                return false;
            }
            if (!File.Exists(trimmed))
            {
                SetStatus(status, -1, "FAIL：文件不存在");
                return false;
            }
            try
            {
                HexImage image = HexMerger.ReadHexFile(trimmed);
                if (boot)
                {
                    HexMerger.ValidateBootImage(image);
                }
                else
                {
                    HexMerger.ValidateAppImage(image);
                    version = HexMerger.ExtractAppVersion(image);
                }
                string suffix = string.IsNullOrEmpty(version) ? string.Empty : "，版本 " + version;
                string text = string.Format(CultureInfo.InvariantCulture,
                    "PASS：{0}，{1}{2}",
                    HexMerger.FormatRange(image.MinAddress, image.MaxAddress), FormatSize(image.ByteCount), suffix);
                SetStatus(status, 1, text);
                return true;
            }
            catch (Exception ex)
            {
                SetStatus(status, -1, "FAIL：" + ex.Message);
                return false;
            }
        }

        private static string FormatSize(int bytes)
        {
            return string.Format(CultureInfo.InvariantCulture, "{0:N0} B ({1:0.00} kB)",
                bytes, bytes / 1024.0);
        }

        private void SetStatus(Label label, int state, string text)
        {
            label.Text = text;
            if (state > 0)
            {
                label.BackColor = PassColor;
                label.ForeColor = SystemColors.ControlText;
            }
            else if (state < 0)
            {
                label.BackColor = FailColor;
                label.ForeColor = SystemColors.ControlText;
            }
            else
            {
                label.BackColor = Color.White;
                label.ForeColor = SystemColors.GrayText;
            }
            _toolTip.SetToolTip(label, text);
        }

        private void UpdateMergeButton()
        {
            if (_mergeButton == null) return;
            bool enabled = !_busy && _bootValid && _appValid
                && _outBox != null && _outBox.Text.Trim().Length > 0
                && _binBox != null && _binBox.Text.Trim().Length > 0;
            _mergeButton.Enabled = enabled && !_busy;
            _mergeButton.Text = _busy ? "正在合并…" : MergeActionText;
        }

        private void SetBusy(bool busy)
        {
            _busy = busy;
            _mergeButton.Enabled = false;
            _mergeButton.Text = busy ? "正在合并…" : MergeActionText;
            _bootBrowse.Enabled = !busy;
            _appBrowse.Enabled = !busy;
            _outBrowse.Enabled = !busy;
            _binBrowse.Enabled = !busy;
            _clearButton.Enabled = !busy;
            Cursor = busy ? Cursors.WaitCursor : Cursors.Default;
            UpdateMergeButton();
            Refresh();
        }

        private void MergeNow()
        {
            if (_busy) return;
            if (!ValidateBootInput() || !ValidateAppInput()) return;

            string outputPath = _outBox.Text.Trim();
            if (outputPath.Length == 0)
            {
                MessageBox.Show(this, "请先指定合并后 HEX 的输出文件路径。", Text,
                    MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }
            string binPath = _binBox.Text.Trim();
            if (binPath.Length == 0)
            {
                MessageBox.Show(this, "请先指定合并后 BIN 的输出文件路径。", Text,
                    MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }

            SetBusy(true);
            try
            {
                MergeResult result = HexMerger.MergeFiles(_bootBox.Text.Trim(), _appBox.Text.Trim(), outputPath, binPath);
                ShowSuccess(result);
                AppendLog("Bootloader HEX 校验通过：" + HexMerger.FormatRange(result.Boot.MinAddress, result.Boot.MaxAddress)
                    + "，" + FormatSize(result.Boot.ByteCount));
                AppendLog("APP1 HEX 校验通过：" + HexMerger.FormatRange(result.App.MinAddress, result.App.MaxAddress)
                    + "，" + FormatSize(result.App.ByteCount)
                    + (string.IsNullOrEmpty(_appVersion) ? string.Empty : "，版本 " + _appVersion));
                AppendLog("地址范围无重叠，合并完成：" + FormatSize(result.MergedDataBytes)
                    + "，" + result.SegmentCount.ToString(CultureInfo.InvariantCulture) + " 个地址段");
                AppendLog("输出 HEX：" + result.OutputPath);
                AppendLog("HEX 回读比对通过，SHA256：" + result.Sha256);
                AppendLog("输出 BIN：" + result.BinOutputPath + "，"
                    + HexMerger.FormatRange(result.BinStartAddress, result.BinEndAddress)
                    + "，" + FormatSize((int)result.BinFileLength));
                AppendLog("BIN 回读比对通过，SHA256：" + result.BinSha256);
            }
            catch (Exception ex)
            {
                ShowFailure(ex.Message);
                AppendLog("合并失败：" + ex.Message);
                MessageBox.Show(this, "合并失败：\r\n" + ex.Message, Text,
                    MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
            finally
            {
                Cursor = Cursors.Default;
                SetBusy(false);
            }
        }

        private void ShowSuccess(MergeResult result)
        {
            _lastOutputPath = result.OutputPath;
            _lastBinOutputPath = result.BinOutputPath;
            _lastSha = result.Sha256;

            _resultIndicator.Text = "PASS";
            _resultIndicator.Tint = PassColor;

            _detailsList.Items.Clear();
            AddDetailRow("Bootloader", HexMerger.FormatRange(result.Boot.MinAddress, result.Boot.MaxAddress),
                FormatSize(result.Boot.ByteCount), "PASS");
            AddDetailRow(string.IsNullOrEmpty(_appVersion) ? "APP1" : "APP1 (版本 " + _appVersion + ")",
                HexMerger.FormatRange(result.App.MinAddress, result.App.MaxAddress),
                FormatSize(result.App.ByteCount), "PASS");
            AddDetailRow("APP2 / 数据分区", "—", "不包含", "未写入");

            _shaLabel.Text = "HEX SHA256：" + result.Sha256;
            _shaLabel.ForeColor = SystemColors.ControlText;
            _openFolderButton.Enabled = true;
            _copyHashButton.Enabled = true;
            _statusBar.Text = "合并成功（HEX + BIN）：" + result.OutputPath;
        }

        private void AddDetailRow(string area, string range, string size, string result)
        {
            ListViewItem item = new ListViewItem(area);
            item.SubItems.Add(range);
            item.SubItems.Add(size);
            item.SubItems.Add(result);
            _detailsList.Items.Add(item);
        }

        private void ShowFailure(string message)
        {
            _lastOutputPath = null;
            _lastBinOutputPath = null;
            _lastSha = null;
            _resultIndicator.Text = "FAIL";
            _resultIndicator.Tint = FailColor;
            _detailsList.Items.Clear();
            _shaLabel.Text = "HEX SHA256：—";
            _shaLabel.ForeColor = SystemColors.GrayText;
            _openFolderButton.Enabled = false;
            _copyHashButton.Enabled = false;
            _statusBar.Text = "合并失败：" + message;
        }

        private void ClearInputs()
        {
            if (_busy) return;
            _updating = true;
            _bootBox.Text = string.Empty;
            _appBox.Text = string.Empty;
            _updating = false;
            ValidateBootInput();
            ValidateAppInput();
            _lastOutputPath = null;
            _lastBinOutputPath = null;
            _lastSha = null;
            _detailsList.Items.Clear();
            _resultIndicator.Text = "未合并";
            _resultIndicator.Tint = Color.Empty;
            _shaLabel.Text = "HEX SHA256：—";
            _shaLabel.ForeColor = SystemColors.GrayText;
            _openFolderButton.Enabled = false;
            _copyHashButton.Enabled = false;
            _logBox.Clear();
            _statusBar.Text = "就绪";
            AppendLog("已清空。请选择 Bootloader 和 APP1 HEX 文件。");
            _bootBox.Focus();
        }

        private void OpenOutputFolder()
        {
            if (string.IsNullOrEmpty(_lastOutputPath) || !File.Exists(_lastOutputPath))
            {
                MessageBox.Show(this, "输出文件不存在，请先执行合并。", Text,
                    MessageBoxButtons.OK, MessageBoxIcon.Information);
                return;
            }
            try
            {
                Process.Start("explorer.exe", "/select,\"" + _lastOutputPath + "\"");
            }
            catch (Exception ex)
            {
                MessageBox.Show(this, "无法打开输出文件夹：\r\n" + ex.Message, Text,
                    MessageBoxButtons.OK, MessageBoxIcon.Warning);
            }
        }

        private void CopyHash()
        {
            if (string.IsNullOrEmpty(_lastSha)) return;
            try
            {
                Clipboard.SetText(_lastSha);
                AppendLog("HEX SHA256 已复制到剪贴板。");
            }
            catch (Exception ex)
            {
                MessageBox.Show(this, "复制失败：\r\n" + ex.Message, Text,
                    MessageBoxButtons.OK, MessageBoxIcon.Warning);
            }
        }

        private void AppendLog(string message)
        {
            if (_logBox == null) return;
            _logBox.AppendText("[" + DateTime.Now.ToString("HH:mm:ss", CultureInfo.InvariantCulture) + "] "
                + message + Environment.NewLine);
        }
    }

    internal sealed class StatusIndicator : Control
    {
        private Color _tint;

        public StatusIndicator()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint
                | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            SetStyle(ControlStyles.Selectable, false);
            TabStop = false;
            AccessibleRole = AccessibleRole.StaticText;
        }

        public Color Tint
        {
            get { return _tint; }
            set
            {
                if (_tint == value) return;
                _tint = value;
                Invalidate();
            }
        }

        protected override void OnTextChanged(EventArgs e)
        {
            base.OnTextChanged(e);
            Invalidate();
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            Rectangle bounds = ClientRectangle;
            ButtonRenderer.DrawButton(e.Graphics, bounds, PushButtonState.Normal);
            if (!_tint.IsEmpty)
            {
                Rectangle content = Rectangle.Inflate(bounds, -3, -3);
                if (content.Width > 0 && content.Height > 0)
                {
                    using (SolidBrush brush = new SolidBrush(_tint))
                        e.Graphics.FillRectangle(brush, content);
                }
            }
            TextRenderer.DrawText(e.Graphics, Text, Font, bounds, ForeColor,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.SingleLine);
        }
    }
}
