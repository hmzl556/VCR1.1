using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using PushButtonState = System.Windows.Forms.VisualStyles.PushButtonState;

namespace VcrFactory {
    internal sealed partial class MainForm {
        internal const int RssiTest = 12;
        internal const int ChipIdTest = 13;
        internal const int IrRecvTest = 14;
        internal static readonly int[] TestProjects = {ChipIdTest, 2, 3, 4, 6, 7, 5, IrRecvTest, 8, RssiTest};
        readonly ComboBox testMode = new ComboBox {DropDownStyle=ComboBoxStyle.DropDownList, Dock=DockStyle.Fill, AccessibleName="测试模式"};
        int activeMode=1;
        readonly CheckedListBox enabledTests = new CheckedListBox();
        readonly TextBox editPassword = new TextBox {Width=116,MaxLength=4,UseSystemPasswordChar=true};
        readonly Button unlockTests = new Button(), saveTests = new Button(), resetHost = new Button(), resetProjects = new Button();
        readonly Button selectAllProjects = new Button();
        readonly Button toneTestButton = new Button(), recordButton = new Button(), stopButton = new Button(), replayButton = new Button();
        readonly Button resetVoiceButton = new Button();
        readonly WavePlayback replay = new WavePlayback();
        DateTime replaySeekAt=DateTime.MaxValue;
        bool replayActive;
        readonly ToolTip hints = new ToolTip();
        readonly TextBox[] audioValues = new TextBox[9];
        bool editingTests;

        static string TestName(int op) {
            switch(op) {
                case 1: return "进入厂测模式";
                case 2: return "固件版本";
                case 3: return "29 键";
                case 4: return "电池电压 (mV)";
                case 5: return "红外发送 (NEC 38k + RC6 36k)";
                case 6: return "CAT1 UART";
                case 7: return "SIM ICCID";
                case ChipIdTest: return "芯片 ChipID";
                case 8: return "MIC 1 kHz 测试";
                case IrRecvTest: return "红外接收 (NEC 38k + RC6 36k)";
                case RssiTest: return "BLE RSSI 射频强度";
                default: throw new ArgumentOutOfRangeException("op");
            }
        }

        internal static Form CreateArmConfirmation() {
            return CreateFactoryConfirmation("进入厂测模式",
                "同时按住待测遥控器上的两个键\r\n菜单键 (K18) + 左方向键 (K8)\r\n点击“确定”后继续按住，直到软件提示松手。",
                "确定","取消");
        }

        internal static Form CreateDebugConfirmation() {
            return CreateFactoryConfirmation("调试模式","工位未标定，本轮将记录为 DEBUG。是否继续？","是(&Y)","否(&N)");
        }

        internal static Form CreateDisconnectNotice() {
            return CreateFactoryConfirmation("关闭厂测工具","确认关闭后，软件会停止扫描、断开遥控器连接，然后退出。",
                "确认关闭","取消");
        }

        internal static Form CreateMessageNotice(string title,string message) {
            var dialogFont=new Font(UiFontFamily,12F);
            var dialog=new Form {
                Text=title, Font=dialogFont,
                AutoScaleDimensions=new SizeF(96,96), AutoScaleMode=AutoScaleMode.Dpi,
                ClientSize=new Size(360,148), StartPosition=FormStartPosition.CenterParent,
                FormBorderStyle=FormBorderStyle.FixedDialog, MaximizeBox=false, MinimizeBox=false,
                ShowInTaskbar=false, ShowIcon=false
            };
            dialog.Disposed+=delegate {dialogFont.Dispose();};
            var layout=new TableLayoutPanel {Dock=DockStyle.Fill,ColumnCount=1,RowCount=2,Padding=new Padding(22,14,22,14)};
            layout.RowStyles.Add(new RowStyle(SizeType.Percent,100));
            layout.RowStyles.Add(new RowStyle(SizeType.Absolute,52));
            var text=new Label {Dock=DockStyle.Fill,TextAlign=ContentAlignment.MiddleLeft,Text=message};
            var actions=new FlowLayoutPanel {Dock=DockStyle.Fill,FlowDirection=FlowDirection.RightToLeft,WrapContents=false};
            var ok=new Button {Text="确定",DialogResult=DialogResult.OK,Size=new Size(104,40),TabIndex=0};
            actions.Controls.Add(ok);
            layout.Controls.Add(text,0,0);
            layout.Controls.Add(actions,0,1);
            dialog.Controls.Add(layout);
            dialog.AcceptButton=ok;
            dialog.CancelButton=ok;
            dialog.ActiveControl=ok;
            return dialog;
        }

        static Form CreateFactoryConfirmation(string title,string message,string confirmText,string cancelText) {
            var dialogFont = new Font(UiFontFamily,12F);
            var dialog = new Form {
                Text=title, Font=dialogFont,
                AutoScaleDimensions=new SizeF(96,96), AutoScaleMode=AutoScaleMode.Dpi,
                ClientSize=new Size(560,192), StartPosition=FormStartPosition.CenterParent,
                FormBorderStyle=FormBorderStyle.FixedDialog, MaximizeBox=false, MinimizeBox=false,
                ShowInTaskbar=false, ShowIcon=false
            };
            dialog.Disposed+=delegate {dialogFont.Dispose();};
            var layout = new TableLayoutPanel {
                Dock=DockStyle.Fill, ColumnCount=1, RowCount=2, Padding=new Padding(22,14,22,14)
            };
            layout.RowStyles.Add(new RowStyle(SizeType.Percent,100));
            layout.RowStyles.Add(new RowStyle(SizeType.Absolute,52));
            var instructions = new Label {
                Dock=DockStyle.Fill, TextAlign=ContentAlignment.MiddleLeft,
                Text=message
            };
            var actions = new FlowLayoutPanel {
                Dock=DockStyle.Fill, FlowDirection=FlowDirection.RightToLeft, WrapContents=false
            };
            var confirm = new Button {Text=confirmText, DialogResult=DialogResult.OK, Size=new Size(132,44), TabIndex=0};
            var cancel=new Button {Text=cancelText, DialogResult=DialogResult.Cancel, Size=confirm.Size, TabIndex=1};
            actions.Controls.Add(cancel);
            actions.Controls.Add(confirm);
            layout.Controls.Add(instructions,0,0);
            layout.Controls.Add(actions,0,1);
            dialog.Controls.Add(layout);
            dialog.AcceptButton=confirm;
            dialog.CancelButton=cancel;
            dialog.ActiveControl=confirm;
            return dialog;
        }

        Control CreateToolbar(SplitContainer workArea) {
            var toolbar=new Panel {Dock=DockStyle.Fill,Margin=new Padding(3,3,4,0)};
            var serial=new FlowLayoutPanel {AutoSize=true,AutoSizeMode=AutoSizeMode.GrowAndShrink,WrapContents=false};
            var connection=new FlowLayoutPanel {AutoSize=true,AutoSizeMode=AutoSizeMode.GrowAndShrink,WrapContents=false};
            var records=new FlowLayoutPanel {AutoSize=true,AutoSizeMode=AutoSizeMode.GrowAndShrink,WrapContents=false};
            var tests=new FlowLayoutPanel {AutoSize=true,AutoSizeMode=AutoSizeMode.GrowAndShrink,WrapContents=false,Top=46};
            var selection=new FlowLayoutPanel {AutoSize=true,AutoSizeMode=AutoSizeMode.GrowAndShrink,WrapContents=false,Top=tests.Top};

            serial.Controls.Add(new Label {Text="Dongle 串口",AutoSize=true,Margin=new Padding(0,10,6,0)});
            ports.DropDownStyle=ComboBoxStyle.DropDownList;
            ports.Width=100;
            ports.Margin=new Padding(0,6,8,0);
            serial.Controls.Add(ports);
            AddButton(serial,refresh,"刷新端口",delegate {RefreshPorts();});
            AddButton(serial,open,"打开串口",delegate {TogglePort();});
            AddButton(connection,scan,"扫描遥控器",delegate {StartScan();});
            AddButton(connection,link,"连接选中设备",delegate {ToggleLink();});
            link.AutoSize=false;
            link.Width=104;
            connectionStatus.Size=link.Size;
            connectionStatus.Margin=link.Margin;
            connection.Controls.Add(connectionStatus);
            hints.SetToolTip(connectionStatus,"显示当前遥控器的连接状态及 Dongle 确认的配对结果。");
            AddButton(records,export,"导出记录",delegate {Export();});
            InitFactory(records);
            history.Margin=new Padding(3,3,0,3);
            InitProjectControls(tests);
            AddButton(selection,selectAllProjects,"全选",delegate {
                if(AllProjectsSelected)ClearProjectSelection();
                else CheckAllProjects();
            });
            selectAllProjects.Margin=new Padding(0,3,3,3);
            AddButton(selection,resetProjects,"重置测试项目",delegate {ClearProjectSelection();});
            selectAllProjects.AutoSize=resetProjects.AutoSize=false;
            selectAllProjects.Width=resetProjects.Width=100;
            hints.SetToolTip(resetProjects,"清除项目勾选和行选择，保留状态及实测结果。");

            toolbar.Controls.AddRange(new Control[]{serial,connection,records,tests,selection});
            toolbar.Layout+=delegate {
                const int groupGap=8;
                int width=toolbar.ClientSize.Width;
                int centerWidth=connection.PreferredSize.Width;
                int leftEdge=serial.PreferredSize.Width+groupGap;
                int rightEdge=width-records.PreferredSize.Width;
                bool fitsOneRow=leftEdge+centerWidth+groupGap<=rightEdge;
                int lastCenterStart=(fitsOneRow?rightEdge-groupGap:width)-centerWidth;
                connection.Left=Math.Max(leftEdge,Math.Min((width-centerWidth)/2,lastCenterStart));
                records.Location=new Point(Math.Max(0,rightEdge),fitsOneRow?0:tests.Top);
                selection.Left=workArea.Panel2.Left-toolbar.Margin.Left;
            };
            workArea.SplitterMoved+=delegate {toolbar.PerformLayout();};
            return toolbar;
        }

        internal bool TestToolbarLayout() {
            var serial=ports.Parent;
            var connection=scan.Parent;
            var records=history.Parent;
            var tests=runTest.Parent;
            var selection=resetProjects.Parent;
            var toolbar=connection.Parent;
            Size initialSize=Size;
            try {
                foreach(Size windowSize in new[]{initialSize,MinimumSize}) {
                    Size=windowSize;
                    PerformLayout();
                    toolbar.PerformLayout();
                    if(serial.Left!=0 || serial.Right>connection.Left || records.Right!=toolbar.ClientSize.Width)return false;
                    if(connectionStatus.Size!=link.Size || connectionStatus.Top!=link.Top || connectionStatus.Left<link.Right)return false;
                    if(selection.Top!=tests.Top || tests.Right>selection.Left ||
                        toolbar.PointToScreen(selection.Location).X!=results.Parent.PointToScreen(results.Location).X)return false;
                    if(selectAllProjects.Right>resetProjects.Left || selectAllProjects.Size!=resetProjects.Size)return false;
                    if(status.Parent.PointToScreen(status.Location).X!=devices.Parent.PointToScreen(devices.Location).X ||
                        status.TextAlign!=ContentAlignment.MiddleLeft)return false;
                    if(records.Top==0) {
                        if(connection.Right>records.Left)return false;
                        int centered=(toolbar.ClientSize.Width-connection.Width)/2;
                        if(centered>=serial.Right+8 && centered+connection.Width+8<=records.Left &&
                            Math.Abs(connection.Left-centered)>1)return false;
                    } else if(records.Top!=tests.Top || records.Left<selection.Right) {
                        return false;
                    }
                }
                return true;
            } finally {Size=initialSize;}
        }

        void InitProjectControls(FlowLayoutPanel bar) {
            AddButton(bar,runTest,"开始所选测试",delegate {RunOrCancelSelectedTest();});
            hints.SetToolTip(runTest,"直接勾选，或按住 Ctrl / Shift 点击项目名称。所选项目按列表顺序执行。");
            AddButton(bar,resetHost,"重置上位机",delegate { ResetHost(); });
            hints.SetToolTip(resetHost,"重置仅针对上位机当前测试状态");
            foreach(int op in TestProjects) {
                rows.Add(op,new ListViewItem(new[]{TestName(op),"",""}) {Tag=op,UseItemStyleForSubItems=false});
                Set(op,"未测试","");
            }
            ReloadProjects();
        }

        static Color ProjectStatusColor(string state) {
            switch(state) {
                case VersionReadState:
                case "PASS": return Color.FromArgb(202,239,211);
                case "FAIL": return Color.FromArgb(255,213,213);
                case "未测试": return Color.White;
                default: return Color.FromArgb(255,240,176);
            }
        }

        bool HasProjectSelection {
            get {return results.CheckedItems.Count>0 || results.SelectedItems.Count>0;}
        }

        bool AllProjectsSelected {
            get {
                if(results.Items.Count==0)return false;
                foreach(ListViewItem row in results.Items)
                    if(!row.Checked && !row.Selected)return false;
                return true;
            }
        }

        bool CanStartSelectedTests() {
            if(!HasProjectSelection)return false;
            foreach(ListViewItem row in results.Items)
                if((row.Checked || row.Selected) && !CanStartManualTest((int)row.Tag))return false;
            return true;
        }

        void RunOrCancelSelectedTest() {
            if(factoryRunning && step==3)CancelKeyTest();
            else StartSelectedTests();
        }

        void StartSelectedTests() {
            if(!CanStartSelectedTests())return;
            // Take the union in display order so a checked and highlighted item only runs once.
            foreach(ListViewItem row in results.Items)
                if(row.Checked || row.Selected)queuedTests.Enqueue((int)row.Tag);
            StartQueuedTest();
        }

        void CheckAllProjects() {
            results.BeginUpdate();
            try {
                foreach(ListViewItem row in results.Items)row.Checked=true;
            } finally {
                results.EndUpdate();
            }
            UpdateControls();
        }

        void ClearProjectSelection() {
            results.BeginUpdate();
            try {
                foreach(ListViewItem row in results.Items)ClearProjectSelection(row);
                results.ClearRangeAnchor();
            } finally {
                results.EndUpdate();
            }
            UpdateControls();
        }

        static void ClearProjectSelection(ListViewItem row) {
            row.Checked=false;
            row.Selected=false;
        }

        Control MakeLeftColumn() {
            var left = new SplitContainer {
                Dock=DockStyle.Fill, Orientation=Orientation.Horizontal,
                Size=new Size(DefaultDeviceColumnWidth-DividerWidth,480), SplitterWidth=DividerWidth,
                Panel1MinSize=96, Panel2MinSize=230, SplitterDistance=226,
                AccessibleName="调整设备列表与测试项高度"
            };
            left.Panel1.Padding=new Padding(3);
            left.Panel2.Padding=new Padding(3);
            left.Panel1.Controls.Add(devices);
            left.Paint+=DrawSplitterGrip;
            var group = new GroupBox {Text="测试项使能", Dock=DockStyle.Fill};
            var body = new TableLayoutPanel {Dock=DockStyle.Fill, RowCount=4, ColumnCount=1};
            body.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            body.RowStyles.Add(new RowStyle(SizeType.Percent,100));
            body.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            body.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            var modeBar = new TableLayoutPanel {AutoSize=true, Dock=DockStyle.Fill, ColumnCount=2, RowCount=1, Margin=Padding.Empty};
            modeBar.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            modeBar.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
            modeBar.Controls.Add(new Label {Text="测试模式", AutoSize=true, Anchor=AnchorStyles.Left},0,0);
            for(int mode=1;mode<=4;mode++) testMode.Items.Add("测试模式"+mode);
            testMode.SelectedIndex=activeMode-1;
            testMode.SelectedIndexChanged+=ChangeTestMode;
            modeBar.Controls.Add(testMode,1,0);
            body.Controls.Add(modeBar,0,0);
            enabledTests.Dock=DockStyle.Fill;
            enabledTests.IntegralHeight=false;
            enabledTests.CheckOnClick=true;
            foreach(int op in TestProjects) enabledTests.Items.Add(TestName(op));
            body.Controls.Add(enabledTests,0,1);
            var editBar = new FlowLayoutPanel {AutoSize=true, Dock=DockStyle.Fill, Margin=new Padding(0), WrapContents=false};
            const string passwordPrompt="请输入密码";
            editPassword.AccessibleName=passwordPrompt;
            editPassword.Margin=new Padding(3,8,0,0);
            editPassword.HandleCreated+=delegate {SendMessage(editPassword.Handle,0x1501,IntPtr.Zero,passwordPrompt);};
            editBar.Controls.Add(editPassword);
            AddButton(editBar,unlockTests,"启用编辑",delegate {
                if(editingTests) {
                    LockProjectEditing();
                } else if(TryUnlockProjects(editPassword.Text)) {
                    UpdateControls();
                } else {
                    MessageBox.Show(this,"配置密码错误。");
                }
            });
            body.Controls.Add(editBar,0,2);
            var saveBar = new FlowLayoutPanel {AutoSize=true, Dock=DockStyle.Fill, Margin=new Padding(0)};
            AddButton(saveBar,saveTests,"保存使能",delegate {
                var selected = new List<int>(limits.Order());
                selected.RemoveAll(op=>!enabledTests.GetItemChecked(Array.IndexOf(TestProjects,op)));
                foreach(int i in enabledTests.CheckedIndices)
                    if(!selected.Contains(TestProjects[i])) selected.Add(TestProjects[i]);
                var updated=limits.WithProjects(selected);
                try {
                    updated.Save(StationFileForMode(activeMode));
                } catch(IOException ex) {
                    MessageBox.Show(this,"保存使能失败："+ex.Message); return;
                } catch(UnauthorizedAccessException ex) {
                    MessageBox.Show(this,"保存使能失败："+ex.Message); return;
                }
                limits=updated;
                ClearCurrentTests();
                ReloadProjects();
                LockProjectEditing();
            });
            body.Controls.Add(saveBar,0,3);
            group.Controls.Add(body);
            left.Panel2.Controls.Add(group);
            LoadProjectChecks();
            return left;
        }

        static void DrawSplitterGrip(object sender,PaintEventArgs e) {
            var split=(SplitContainer)sender;
            Rectangle divider=split.SplitterRectangle;
            e.Graphics.FillRectangle(SystemBrushes.Control,divider);
            int centerX=divider.Left+divider.Width/2-1;
            int centerY=divider.Top+divider.Height/2-1;
            for(int offset=-6;offset<=6;offset+=6) {
                int x=centerX+(split.Orientation==Orientation.Horizontal?offset:0);
                int y=centerY+(split.Orientation==Orientation.Vertical?offset:0);
                e.Graphics.FillEllipse(SystemBrushes.ControlDark,x,y,3,3);
            }
        }

        internal bool TestContentSplitters() {
            var left=(SplitContainer)devices.Parent.Parent;
            var workArea=(SplitContainer)left.Parent.Parent;
            Size initialSize=Size;
            int initialHeight=left.SplitterDistance, initialWidth=workArea.SplitterDistance;
            try {
                left.SplitterDistance=left.ClientSize.Height-left.SplitterWidth-left.Panel2MinSize;
                workArea.SplitterDistance=workArea.ClientSize.Width-workArea.SplitterWidth-workArea.Panel2MinSize;
                Size=MinimumSize;
                PerformLayout();
                if(left.Panel2.Bottom>left.ClientSize.Height || workArea.Panel2.Right>workArea.ClientSize.Width)return false;
                int maxHeight=left.ClientSize.Height-left.SplitterWidth-left.Panel2MinSize;
                if(left.IsSplitterFixed || maxHeight<=left.Panel1MinSize)return false;
                left.SplitterDistance=left.Panel1MinSize;
                int shortListHeight=devices.Height;
                int tallProjectHeight=left.Panel2.Controls[0].Height;
                left.SplitterDistance=maxHeight;
                if(devices.Height<=shortListHeight || left.Panel2.Controls[0].Height>=tallProjectHeight ||
                    left.Panel2.Height!=left.Panel2MinSize)return false;

                int maxWidth=workArea.ClientSize.Width-workArea.SplitterWidth-workArea.Panel2MinSize;
                if(workArea.IsSplitterFixed || maxWidth<=workArea.Panel1MinSize)return false;
                workArea.SplitterDistance=workArea.Panel1MinSize;
                int narrowListWidth=devices.Width, wideResultWidth=results.Width;
                workArea.SplitterDistance=maxWidth;
                var selection=selectAllProjects.Parent;
                var records=history.Parent;
                foreach(Control cell in audioValues[0].Parent.Controls) {
                    if(!(cell is Label))continue;
                    var metricName=cell as MetricNameLabel;
                    string display=metricName==null?cell.Text:metricName.DisplayText;
                    string[] lines=display.Split('\n');
                    foreach(string line in lines) {
                        Size textSize=metricName==null?TextRenderer.MeasureText(line,cell.Font):metricName.MeasureLine(line);
                        if(textSize.Width>cell.ClientSize.Width || textSize.Height*lines.Length>cell.ClientSize.Height)
                            throw new InvalidOperationException("Audio metric does not fit: "+line+" "+textSize+" in "+cell.ClientSize);
                    }
                }
                return devices.Width>narrowListWidth && results.Width<wideResultWidth &&
                    workArea.Panel2.Width==workArea.Panel2MinSize &&
                    selection.Parent.PointToScreen(selection.Location).X==results.Parent.PointToScreen(results.Location).X &&
                    (records.Top!=selection.Top || selection.Right<=records.Left);
            } finally {
                Size=initialSize;
                PerformLayout();
                left.SplitterDistance=initialHeight;
                workArea.SplitterDistance=initialWidth;
            }
        }

        string StationFileForMode(int mode) {
            return mode==1 ? stationFile : Path.Combine(Path.GetDirectoryName(stationFile),"station-mode"+mode+".ini");
        }

        void ChangeTestMode(object sender,EventArgs e) {
            int mode=testMode.SelectedIndex+1;
            if(mode==activeMode)return;
            if(!testMode.Enabled || mode<1) {
                testMode.SelectedIndex=activeMode-1;
                return;
            }
            StationLimits next;
            try {
                string path=StationFileForMode(mode);
                if(mode==1 || File.Exists(path)) {
                    next=StationLimits.Read(path);
                } else {
                    next=StationLimits.Read(stationFile);
                    next.Confirmed=false;
                }
            } catch(Exception ex) {
                if(!(ex is IOException) && !(ex is UnauthorizedAccessException))throw;
                testMode.SelectedIndex=activeMode-1;
                MessageBox.Show(this,"读取测试模式失败："+ex.Message);
                return;
            }
            activeMode=mode;
            limits=next;
            ClearCurrentTests();
            ReloadProjects();
            LockProjectEditing();
            status.Text="已切换至"+testMode.Text;
        }

        [DllImport("user32.dll",CharSet=CharSet.Unicode)]
        static extern IntPtr SendMessage(IntPtr window,int message,IntPtr parameter,string text);

        void ReloadProjects() {
            results.BeginUpdate();
            foreach(ListViewItem row in results.Items)ClearProjectSelection(row);
            results.ClearRangeAnchor();
            results.Items.Clear();
            foreach(int op in limits.Order()) results.Items.Add(rows[op]);
            results.EndUpdate();
        }

        void LoadProjectChecks() {
            int[] enabled=limits.Order();
            for(int i=0;i<TestProjects.Length;i++)
                enabledTests.SetItemChecked(i,Array.IndexOf(enabled,TestProjects[i])>=0);
        }

        void LockProjectEditing() {
            editingTests=false;
            editPassword.Clear();
            LoadProjectChecks();
            UpdateControls();
        }

        bool TryUnlockProjects(string password) {
            editPassword.Clear();
            if(password!="0000") return false;
            editingTests=true;
            return true;
        }

        void ResetHost() {
            if(!CanResetHost) return;
            ClearCurrentTests();
            log.Clear();
            LockProjectEditing();
            status.Text="上位机测试状态已重置";
        }

        bool CanResetHost {
            get {return !connecting && !scanning && !autoArmWaiting && pending=="" && step==0 && queuedTests.Count==0;}
        }

        void InitAudioPanels(Control panel) {
            var audio = new GroupBox {Text="MIC 语音测试", Dock=DockStyle.Bottom, Height=284};
            var layout = new TableLayoutPanel {Dock=DockStyle.Fill, ColumnCount=1, RowCount=3};
            layout.RowStyles.Add(new RowStyle(SizeType.Absolute,40));
            layout.RowStyles.Add(new RowStyle(SizeType.Percent,100));
            layout.RowStyles.Add(new RowStyle(SizeType.Absolute,84));
            panel.SizeChanged+=delegate {
                // Narrow columns need a second line for the abbreviated metric names.
                int extra=panel.ClientSize.Width<740?56:0;
                layout.RowStyles[2].Height=84+extra;
                audio.Height=284+extra;
            };
            var audioBar=new TableLayoutPanel {Dock=DockStyle.Fill,ColumnCount=2,RowCount=1,Margin=Padding.Empty};
            audioBar.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
            audioBar.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            var bar=new FlowLayoutPanel {Dock=DockStyle.Fill,WrapContents=false,Margin=Padding.Empty};
            var resetBar=new FlowLayoutPanel {AutoSize=true,Dock=DockStyle.Fill,WrapContents=false,Margin=Padding.Empty};
            AddButton(bar,toneTestButton,"1kHz 测试",delegate {StartManualTest(8);});
            AddButton(bar,recordButton,"录音",delegate {if(CanStartManualTest(8)) EnterStep(8,false);});
            AddButton(bar,stopButton,"停止",delegate {
                if(replayActive) {
                    StopReplay();
                    UpdateControls();
                } else if(step==8 && !voiceStopSent) {
                    toneCompleted=toneTest && DateTime.UtcNow>=toneEnd;
                    voiceStoppedEarly=toneTest && !toneCompleted;
                    RequestVoiceStop();
                    UpdateControls();
                }
            });
            AddButton(bar,replayButton,"回放",delegate {
                if(!waveView.HasRecording)return;
                PlayRecording(waveView.Position==waveView.Recording.Length?0:waveView.Position);
            });
            AddButton(resetBar,resetVoiceButton,"重置语音",delegate {ResetVoiceTest();});
            hints.SetToolTip(resetVoiceButton,"清空当前语音测试结果、波形和播放位置。");
            audioBar.Controls.Add(bar,0,0);
            audioBar.Controls.Add(resetBar,1,0);
            layout.Controls.Add(audioBar,0,0);
            waveView.Dock=DockStyle.Fill;
            waveView.SeekRequested+=delegate {
                if(replayActive)replaySeekAt=DateTime.UtcNow.AddMilliseconds(100);
            };
            layout.Controls.Add(waveView,0,1);
            var metrics=new TableLayoutPanel {Dock=DockStyle.Fill, ColumnCount=9, RowCount=3,
                BackColor=SystemColors.Control, Padding=new Padding(2,0,2,0)};
            string[] names={"信号频率","信号幅值","信噪比","总谐波失真","采样率","丢帧率","有效帧","缺失帧","无效帧"};
            string[] abbreviations={"（freq）","（Vol）","（SNR）","（THD）"};
            string[] units={"Hz","dBFS","dB","%","Hz","%","帧","帧","帧"};
            const int valueWidth=56;
            const int nameGap=3;
            int[] nameWidthPercents={35,31,34};
            int[] unitWidths={32,47,32};
            for(int i=0;i<3;i++) {
                metrics.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute,0));
                metrics.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute,valueWidth));
                metrics.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute,unitWidths[i]));
                metrics.RowStyles.Add(new RowStyle(SizeType.Percent,100f/3));
            }
            for(int i=0;i<names.Length;i++) {
                int column=i%3*3, row=i/3;
                var name=new MetricNameLabel(names[i],i<abbreviations.Length?abbreviations[i]:null);
                name.Dock=DockStyle.Fill;
                name.Margin=Padding.Empty;
                var value=new TextBox {ReadOnly=true, BackColor=SystemColors.Window, TextAlign=HorizontalAlignment.Right,
                    BorderStyle=BorderStyle.Fixed3D, Anchor=AnchorStyles.Left|AnchorStyles.Right, Margin=Padding.Empty,
                    TabStop=false, AccessibleName=name.Text+" "+units[i]};
                var unit=new Label {Text=units[i], Dock=DockStyle.Fill, TextAlign=ContentAlignment.MiddleLeft,
                    Margin=new Padding(5,0,0,0)};
                audioValues[i]=value;
                metrics.Controls.Add(name,column,row);
                metrics.Controls.Add(value,column+1,row);
                metrics.Controls.Add(unit,column+2,row);
            }
            EventHandler fitMetricColumns=delegate {
                int available=metrics.ClientSize.Width-metrics.Padding.Horizontal-3*valueWidth-
                    unitWidths[0]-unitWidths[1]-unitWidths[2];
                if(available<=0)return;

                metrics.SuspendLayout();
                try {
                    int remaining=available;
                    for(int i=0;i<3;i++) {
                        int column=i*3;
                        int allocated=i==2?remaining:available*nameWidthPercents[i]/100;
                        remaining-=allocated;
                        int longest=0;
                        for(int row=0;row<3;row++) {
                            var name=(MetricNameLabel)metrics.GetControlFromPosition(column,row);
                            longest=Math.Max(longest,name.MeasureLine(name.Text).Width);
                        }
                        // Keep extra width after the unit instead of between the label and value box.
                        int nameWidth=Math.Min(allocated,longest+nameGap);
                        metrics.ColumnStyles[column].Width=nameWidth;
                        metrics.ColumnStyles[column+2].Width=unitWidths[i]+allocated-nameWidth;
                    }
                } finally {
                    metrics.ResumeLayout(true);
                }
            };
            metrics.SizeChanged+=fitMetricColumns;
            metrics.FontChanged+=fitMetricColumns;
            layout.Controls.Add(metrics,0,2);
            fitMetricColumns(metrics,EventArgs.Empty);
            audio.Controls.Add(layout);
            panel.Controls.Add(audio);
            audio.BringToFront();
            audioPanel=audio;
            ShowAudioMetrics(null,null);
        }

        void ShowAudioMetrics(VoiceCapture voice,AudioMetrics audio) {
            SetAudioValue(AudioField.Frequency,audio==null?null:audio.Frequency.ToString("F1"));
            SetAudioValue(AudioField.Amplitude,audio==null?null:audio.Amplitude.ToString("F1"));
            SetAudioValue(AudioField.Snr,audio==null?null:audio.Snr.ToString("F1"));
            SetAudioValue(AudioField.Thd,audio==null?null:audio.Thd.ToString("F2"));
            SetAudioValue(AudioField.SampleRate,voice==null || !voice.Started?null:AudioMetrics.SampleRate.ToString());
            SetAudioValue(AudioField.Loss,voice==null || !voice.Started?null:voice.Loss.ToString("F1"));
            SetAudioValue(AudioField.Received,voice==null?null:voice.Received.ToString());
            SetAudioValue(AudioField.Lost,voice==null?null:voice.Lost.ToString());
            SetAudioValue(AudioField.Invalid,voice==null?null:voice.Invalid.ToString());
        }

        void SetAudioValue(AudioField field,string value) {
            var box=audioValues[(int)field];
            box.Text=value??"";
            box.BackColor=SystemColors.Window;
        }

        internal bool TestAudioMetricFields() {
            var metrics=(TableLayoutPanel)audioValues[0].Parent;
            if(metrics.GetControlFromPosition(0,0).Text!="信号频率（freq）：" ||
                metrics.BackColor!=SystemColors.Control || metrics.RowCount!=3 || metrics.ColumnCount!=9 ||
                !Array.TrueForAll(audioValues,value=>value.Text.Length==0))return false;
            var stats=new VoiceCapture {Started=true,Received=280,Lost=109,Invalid=0};
            ShowAudioMetrics(stats,null);
            if(audioValues[0].Text.Length!=0 || audioValues[4].Text!="16000" ||
                audioValues[5].Text!=stats.Loss.ToString("F1") || audioValues[8].Text!="0")return false;

            var measured=new AudioMetrics {Frequency=1000,Amplitude=-34.3,Snr=16.7,Thd=1.01};
            ShowAudioMetrics(stats,measured);
            string[] expected={measured.Frequency.ToString("F1"),measured.Amplitude.ToString("F1"),
                measured.Snr.ToString("F1"),measured.Thd.ToString("F2"),"16000",stats.Loss.ToString("F1"),"280","109","0"};
            for(int i=0;i<audioValues.Length;i++) {
                int column=i%3*3, row=i/3;
                var name=(MetricNameLabel)metrics.GetControlFromPosition(column,row);
                if(!audioValues[i].ReadOnly || audioValues[i].Text!=expected[i] ||
                    metrics.GetColumn(audioValues[i])!=column+1 || metrics.GetRow(audioValues[i])!=row ||
                    name.Left!=metrics.GetControlFromPosition(column,0).Left ||
                    audioValues[i].Left!=audioValues[i%3].Left)return false;
            }

            ResetAudio();
            return Array.TrueForAll(audioValues,value=>value.Text.Length==0) && TestMicFailureDisplay();
        }

        bool TestMicFailureDisplay() {
            limits=StationLimits.Parse(new[]{"RssiAverageMin=-65","AmpMin=-35","Confirmed=1"});
            capture=new VoiceCapture {Started=true,Ended=true,Received=394,Lost=1};
            toneCompleted=true;
            var measured=new AudioMetrics {Frequency=1000,Amplitude=-35.2,Snr=13.9,Thd=1.96};
            ShowAudioMetrics(capture,measured);
            string detail;
            string amplitude=String.Format("幅值偏低（{0:F1} dBFS，要求 ≥ {1:F1} dBFS）",measured.Amplitude,limits.AmpMin);
            var failColor=ProjectStatusColor("FAIL");
            if(ShowMicResult(measured,null,null,"实测数据",out detail)!="FAIL" ||
                !rows[8].SubItems[2].Text.StartsWith(amplitude,StringComparison.Ordinal) ||
                audioValues[(int)AudioField.Amplitude].BackColor!=failColor ||
                audioValues[(int)AudioField.Snr].BackColor!=SystemColors.Window)return false;

            measured.Snr=11;
            capture.Lost=20;
            ShowAudioMetrics(capture,measured);
            if(ShowMicResult(measured,null,null,"实测数据",out detail)!="FAIL" ||
                !rows[8].SubItems[2].Text.StartsWith("丢帧率超限、幅值偏低、信噪比不足",StringComparison.Ordinal) ||
                !rows[8].ToolTipText.Contains(Environment.NewLine+amplitude) ||
                audioValues[(int)AudioField.Loss].BackColor!=failColor ||
                audioValues[(int)AudioField.Snr].BackColor!=failColor)return false;
            testOrder=new[]{8};
            foreach(var record in RunRows()) if(record[10]!=detail)return false;

            limits.Confirmed=false;
            capture.Lost=1;
            ShowAudioMetrics(capture,measured);
            if(ShowMicResult(measured,null,null,"实测数据",out detail)!="已测" ||
                !Array.TrueForAll(audioValues,box=>box.BackColor==SystemColors.Window))return false;

            ResetAudio();
            capture=new VoiceCapture();
            if(ShowMicResult(null,"语音启动超时",null,"实测数据",out detail)!="未完成" ||
                !rows[8].SubItems[2].Text.StartsWith("语音启动超时",StringComparison.Ordinal))return false;
            ResetAudio();
            return Array.TrueForAll(audioValues,box=>box.Text=="" && box.BackColor==SystemColors.Window);
        }

        sealed class MetricNameLabel : Label {
            const TextFormatFlags LineFormat=TextFormatFlags.Left|TextFormatFlags.VerticalCenter|
                TextFormatFlags.SingleLine|TextFormatFlags.NoPrefix|TextFormatFlags.NoPadding;
            readonly string wrappedText;

            public MetricNameLabel(string name,string abbreviation) {
                Text=name+abbreviation+"：";
                wrappedText=abbreviation==null?Text:name+"\n"+abbreviation+"：";
            }

            public string DisplayText {
                get {return MeasureLine(Text).Width>ClientSize.Width?wrappedText:Text;}
            }

            public Size MeasureLine(string line) {
                return TextRenderer.MeasureText(line,Font,Size.Empty,LineFormat);
            }

            protected override void OnPaint(PaintEventArgs e) {
                string[] lines=DisplayText.Split('\n');
                int lineHeight=Font.Height;
                var bounds=new Rectangle(0,(ClientSize.Height-lineHeight*lines.Length)/2,ClientSize.Width,lineHeight);
                foreach(string line in lines) {
                    TextRenderer.DrawText(e.Graphics,line,Font,bounds,ForeColor,LineFormat);
                    bounds.Offset(0,lineHeight);
                }
            }
        }

        void StopReplay() {
            replayActive=false;
            replaySeekAt=DateTime.MaxValue;
            try {replay.Stop();}
            catch(IOException ex){WriteLog("停止回放："+ex.Message);}
        }

        void PlayRecording(int start) {
            StopReplay();
            waveView.SetPosition(start);
            if(start<waveView.Recording.Length) {
                try {
                    replay.Play(waveView.Recording,start);
                    replayActive=true;
                } catch(Exception ex) {
                    status.Text="回放失败："+ex.Message;
                }
            }
            UpdateControls();
        }

        void UpdateReplayPosition() {
            if(!replayActive)return;
            if(replaySeekAt!=DateTime.MaxValue) {
                if(DateTime.UtcNow>=replaySeekAt)PlayRecording(waveView.Position);
                return;
            }
            try {
                int sample;
                bool playing=replay.ReadPosition(out sample);
                waveView.SetPosition(sample);
                if(playing)return;
            } catch(IOException ex) {
                status.Text="回放失败："+ex.Message;
            }
            StopReplay();
            UpdateControls();
        }

        void ResetVoiceTest() {
            if(step==8)return;
            ResetAudio();
            completedTests.Remove(8);
            Set(8,"未测试","");
            if(step==0)status.Text="语音测试已重置";
            UpdateControls();
        }

        internal bool TestSelectedProjectOrder() {
            limits=limits.WithProjects(new[]{4,2,6,8,RssiTest});
            ReloadProjects();
            if(results.Handle==IntPtr.Zero || !results.CheckBoxes || !results.MultiSelect)return false;
            handle=0;gattReady=armed=true;
            BeginRun(limits.Order());

            results.SelectProject(rows[4],false,false);
            results.SelectProject(rows[6],true,false);
            if(results.SelectedItems.Count!=3 || !rows[2].Selected || rows[8].Selected)return false;
            ClearProjectSelection();
            if(CanStartSelectedTests() || runTest.Enabled || rows[2].SubItems[1].BackColor!=Color.White)return false;
            CheckAllProjects();
            if(results.CheckedItems.Count!=results.Items.Count || !selectAllProjects.Enabled ||
                selectAllProjects.Text!="取消全选" ||
                !runTest.Enabled || step!=0 || rows[2].SubItems[1].Text!="未测试")return false;
            ClearProjectSelection();
            if(HasProjectSelection || !selectAllProjects.Enabled || selectAllProjects.Text!="全选")return false;
            rows[6].Selected=true;
            rows[RssiTest].Checked=true;
            rows[4].Checked=true;
            rows[4].Selected=true;
            if(!runTest.Enabled)return false;
            StartSelectedTests();
            if(step!=4 || queuedTests.Count!=2 || queuedTests.Peek()!=6 ||
                rows[4].SubItems[1].BackColor!=Color.FromArgb(255,240,176))return false;

            limits.Confirmed=true;
            due=0;pending="FACTORY:4";
            OnPacket(0,new byte[]{0xF7,0x56,0x46,4,0x8A,0x0F});
            PollFactory();
            if(step!=0 || queuedTests.Count!=2 || CanResetHost || CanStartManualTest(8))return false;
            if(rows[4].Checked || rows[4].Selected || rows[4].SubItems[1].BackColor!=Color.FromArgb(202,239,211))return false;
            if(!rows[6].Selected || !rows[RssiTest].Checked || !resetProjects.Enabled)return false;
            ClearProjectSelection();
            if(HasProjectSelection || resetProjects.Enabled || queuedTests.Count!=2 ||
                rows[4].SubItems[1].Text!="PASS" || rows[4].SubItems[2].Text!="3978 mV")return false;
            rows[2].Selected=true;
            OnLine("OK");
            PollFactory();
            if(step!=6 || due!=6 || queuedTests.Count!=1 || rows[2].SubItems[1].Text!="未测试")return false;
            rows[6].Selected=true;
            OnPacket(0,new byte[]{0xF7,0x56,0x46,255,6});
            PollFactory();
            if(step!=RssiTest || rows[6].Selected || !rows[2].Selected || !completedTests.Contains(6) || rows[6].SubItems[1].Text!="FAIL" ||
                rows[6].SubItems[1].BackColor!=Color.FromArgb(255,213,213))return false;
            ExpectRssi(DateTime.UtcNow);
            AckRssi(false);
            if(step!=0 || queuedTests.Count!=0)return false;

            Set(RssiTest,"未测试","");
            rows[2].Selected=false;
            rows[RssiTest].Checked=rows[8].Checked=true;
            StartSelectedTests();
            if(step!=8 || queuedTests.Count!=1)return false;
            OnPacket(0,new byte[]{0xF7,0x56,0x46,255,8});
            PollFactory();
            return step==0 && queuedTests.Count==0 && !rows[8].Checked &&
                rows[RssiTest].Checked && rows[RssiTest].SubItems[1].Text=="未测试";
        }

        internal bool TestV04() {
            var legacy=StationLimits.Parse(new[]{"TestOrder=2,3,4,6,7,5,11,8","RssiMin=-75","Confirmed=1","Version=obsolete"});
            int[] legacyOrder=legacy.Order();
            if(legacy.Confirmed || legacy.RssiAverageMin!=-65 || legacy.RssiSamples!=20 || legacyOrder.Length!=10 ||
                legacyOrder[0]!=ChipIdTest || legacyOrder[9]!=RssiTest ||
                TestProjects[0]!=ChipIdTest || TestProjects[1]!=2)return false;
            var moved=StationLimits.Parse(new[]{"TestOrder=2,7,13,4","RssiAverageMin=-65"});
            if(moved.Order().Length!=4 || moved.Order()[0]!=ChipIdTest || moved.Order()[1]!=2)return false;
            if(Array.Exists(legacy.Lines(),line=>line.StartsWith("Version=",StringComparison.Ordinal)))return false;
            var subset=StationLimits.Parse(new[]{"TestOrder=2,7","RssiMin=-75"});
            if(subset.Order().Length!=2 || editingTests || TryUnlockProjects("0001") || !TryUnlockProjects("0000"))return false;
            limits=legacy.WithProjects(new[]{RssiTest});
            limits.Confirmed=true;
            limits.RssiSamples=2;
            Directory.CreateDirectory(Path.GetDirectoryName(stationFile));
            limits.Save(stationFile);
            limits.Save(stationFile);
            limits=StationLimits.Read(stationFile);
            ReloadProjects();
            LockProjectEditing();
            if(editingTests || results.Items.Count!=1 || (int)results.Items[0].Tag!=RssiTest || enabledTests.CheckedItems.Count!=1)return false;
            handle=0;gattReady=true;target="112233AABBCC";
            BeginRun(limits.Order());
            if(armed || step!=0 || CanStartManualTest(8) || OverallResult()!="PARTIAL")return false;
            StartManualTest(RssiTest);
            ExpectRssi(DateTime.UtcNow);
            ReadRssi("+GRSSI:0001,-35");
            ReadRssi("+GRSSI:0000,127");
            ReadRssi("+GRSSI:0000,-70");
            if(rssiValues.Count!=0)return false;
            AckRssi(true);
            ExpectRssi(DateTime.UtcNow);
            AckRssi(true);
            ReadRssi("+GRSSI:0000,-60");
            if(step!=0 || OverallResult()!="PASS" || rssiValues.Count!=2 ||
                rows[RssiTest].SubItems[2].Text!="2/2 次；平均 -65.0，最大 -60，最小 -70 dBm")return false;
            if(!MatchesHistory(new[]{"20261219_172008_082_112233AABBCC","","",target,"89860000000000001234","03070000","DEBUG","","",""},
                new DateTime(2026,12,19,17,20,0),new DateTime(2026,12,19,17,20,8),"11:22:33","","001234","0307","DEBUG"))return false;
            if(MatchesHistory(new[]{"20261219_172008_082_112233AABBCC","","",target,"00112233445566778899AABBCCDDEEFF",
                "89860000000000001234","03070000","DEBUG","","",""},
                new DateTime(2026,12,19,17,20,9),new DateTime(2026,12,19,18,0,0),"11:22:33","00112233","001234","0307","DEBUG"))return false;
            if(!MatchesHistory(new[]{"20261219_172008_082_112233AABBCC","","",target,"00112233445566778899AABBCCDDEEFF",
                "89860000000000001234","03070000","DEBUG","","",""},
                new DateTime(2026,12,19,17,20,8),new DateTime(2026,12,19,17,20,8),"11:22:33","00112233","001234","0307","DEBUG"))return false;
            StartManualTest(RssiTest);
            ExpectRssi(DateTime.UtcNow.AddSeconds(-4));
            PollRssi(DateTime.UtcNow);
            if(step!=0 || OverallResult()!="PARTIAL" || CanStartManualTest(RssiTest))return false;
            keyCount=1;keyMask=1;UpdateKeyDisplay();
            waveView.SetRecording(new[]{0.25,0.5});
            waveView.SetPosition(1);
            Set(8,"PASS","test");
            string rssiResult=rows[RssiTest].SubItems[2].Text;
            ResetVoiceTest();
            if(waveView.HasRecording || waveView.Position!=0 || rows[8].SubItems[1].Text!="未测试" ||
                rows[RssiTest].SubItems[2].Text!=rssiResult || keyCount!=1)return false;
            waveView.SetRecording(new[]{0.25});
            ResetHost();
            return !factoryRunning && handle==0 && gattReady && keyCount==0 && remoteKeys.TestedMask==0
                && !waveView.HasRecording && runId=="" && rows[RssiTest].SubItems[1].Text=="未测试"
                && StationLimits.Read(stationFile).Order().Length==1;
        }

        internal bool TestCancelKeyTest() {
            limits=limits.WithProjects(new[]{2,3,4});
            limits.Confirmed=true;
            handle=0;gattReady=armed=true;
            BeginRun(limits.Order());
            Set(2,VersionReadState,"03070000");
            completedTests.Add(2);
            rows[3].Checked=rows[4].Checked=true;
            RunOrCancelSelectedTest();
            if(step!=3 || !runTest.Enabled || runTest.Text!="取消按键测试" || queuedTests.Count!=1)return false;
            due=0;pending="FACTORY:3";
            OnLine("OK");
            var started=new byte[]{0xF7,0x56,0x46,3};
            OnPacket(0,started);
            OnPacket(0,new byte[]{0xF7,0x56,0x46,0x83,1});
            RunOrCancelSelectedTest();
            OnPacket(0,new byte[]{0xF7,0x56,0x46,0x83,2});
            if(step!=0 || !factory.Enabled || keyCount!=1 || remoteKeys.TestedMask!=1 || rows[3].Checked ||
                rows[3].SubItems[1].Text!="未完成" || !rows[3].SubItems[2].Text.StartsWith("手动取消；1/29") ||
                OverallResult()!="PARTIAL" || queuedTests.Count!=0 || rows[4].SubItems[1].Text!="未测试" ||
                !completedTests.Contains(2) || rows[2].SubItems[1].Text!=VersionReadState || runTest.Text!="开始所选测试")return false;

            StartManualTest(3);
            if(step!=3 || keyCount!=0)return false;
            RunOrCancelSelectedTest();
            if(step!=0 || due!=0 || !CanStartManualTest(3))return false;

            StartManualTest(3);
            due=0;pending="FACTORY:3";
            RunOrCancelSelectedTest();
            if(step!=0 || pending!="FACTORY:3" || cancelledKeyStartEnd==DateTime.MinValue)return false;
            OnLine("OK");
            if(CanStartManualTest(4) || !factory.Enabled)return false;
            OnPacket(0,started);
            if(!CanStartManualTest(3))return false;

            StartManualTest(3);
            due=0;pending="FACTORY:3";
            RunOrCancelSelectedTest();
            OnLine("ERROR:1");
            if(!CanStartManualTest(3) || !factoryRunning)return false;

            StartManualTest(3);
            due=0;pending="FACTORY:3";
            RunOrCancelSelectedTest();
            OnLine("OK");
            PollCancelledKeyStart(cancelledKeyStartEnd);
            return factory.Enabled && needsReconnect && !CanStartManualTest(3) && OverallResult()=="PARTIAL";
        }

        internal bool TestModeProfiles() {
            if(activeMode!=1 || testMode.SelectedIndex!=0 || testMode.Text!="测试模式1" ||
                testMode.Items.Count!=4 || !limits.Confirmed)return false;
            Set(RssiTest,"PASS","test");
            testMode.SelectedIndex=1;
            string mode2File=StationFileForMode(2);
            if(activeMode!=2 || limits.Confirmed || limits.RssiSamples!=2 || results.Items.Count!=1 ||
                rows[RssiTest].SubItems[1].Text!="未测试" || File.Exists(mode2File))return false;

            var mode2=limits.WithProjects(new[]{RssiTest,4});
            mode2.RssiSamples=8;
            mode2.Save(mode2File);
            for(int mode=3;mode<=4;mode++) {
                testMode.SelectedIndex=mode-1;
                if(activeMode!=mode || limits.Confirmed || limits.RssiSamples!=2 ||
                    File.Exists(StationFileForMode(mode)))return false;
            }
            testMode.SelectedIndex=0;
            if(activeMode!=1 || !limits.Confirmed || limits.RssiSamples!=2 || enabledTests.CheckedItems.Count!=1)return false;
            testMode.SelectedIndex=1;
            if(limits.RssiSamples!=8 || results.Items.Count!=2 || enabledTests.CheckedItems.Count!=2)return false;

            handle=0;gattReady=armed=true;target="112233AABBCC";
            BeginRun(limits.Order());
            testMode.SelectedIndex=0;
            return factoryRunning && !testMode.Enabled && activeMode==2 && testMode.SelectedIndex==1;
        }
    }

    internal sealed class ConnectionStatusIndicator : Control {
        Color tint;

        public ConnectionStatusIndicator() {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint |
                ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw,true);
            SetStyle(ControlStyles.Selectable,false);
            TabStop=false;
            AccessibleRole=AccessibleRole.StaticText;
        }

        public Color Tint {
            get {return tint;}
            set {
                if(tint==value)return;
                tint=value;
                Invalidate();
            }
        }

        protected override void OnTextChanged(EventArgs e) {
            base.OnTextChanged(e);
            Invalidate();
        }

        protected override void OnPaint(PaintEventArgs e) {
            Rectangle bounds=ClientRectangle;
            ButtonRenderer.DrawButton(e.Graphics,bounds,PushButtonState.Normal);
            if(!tint.IsEmpty) {
                // Tint the content inside the themed button frame.
                Rectangle content=Rectangle.Inflate(bounds,-3,-3);
                if(content.Width>0 && content.Height>0)
                    using(var brush=new SolidBrush(tint))e.Graphics.FillRectangle(brush,content);
            }
            TextRenderer.DrawText(e.Graphics,Text,Font,bounds,ForeColor,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.SingleLine);
        }
    }
}
