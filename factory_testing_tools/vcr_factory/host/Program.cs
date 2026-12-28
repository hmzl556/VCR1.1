using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.IO.Ports;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace VcrFactory {
    internal sealed class Advertisement {
        public string Mac, Name;
        public int Type, Rssi;
        public static Advertisement Parse(string line) {
            Match m = Regex.Match(line, @"^\+ADVINFO:([0-9a-fA-F]{12}),([01]),(-?[0-9]+)(?:,([0-9a-fA-F]*))?$");
            if (!m.Success) return null;
            int rssi;
            if (!Int32.TryParse(m.Groups[3].Value, NumberStyles.Integer, CultureInfo.InvariantCulture, out rssi) || rssi < -127 || rssi > 20) return null;
            string hex = m.Groups[4].Value;
            if (hex.Length % 2 != 0 || hex.Length > 62) return null;
            byte[] data = new byte[hex.Length/2];
            for (int i = 0; i < data.Length; i++) data[i] = Convert.ToByte(hex.Substring(i*2,2),16);
            string name = "";
            for (int p = 0; p < data.Length;) {
                int n = data[p++];
                if (n == 0) break;
                if (p+n > data.Length) return null;
                if (data[p] == 8 || data[p] == 9) name = Encoding.UTF8.GetString(data,p+1,n-1);
                p += n;
            }
            return new Advertisement { Mac=m.Groups[1].Value.ToUpperInvariant(), Type=Int32.Parse(m.Groups[2].Value), Rssi=rssi, Name=name };
        }
    }

    internal sealed class LineBuffer {
        private readonly StringBuilder buf = new StringBuilder();
        private bool discard;
        public void Feed(string chunk, Action<string> line) {
            foreach (char c in chunk) {
                if (c == '\r' || c == '\n') {
                    if (!discard && buf.Length != 0) line(buf.ToString());
                    buf.Clear(); discard=false;
                } else if (!discard) {
                    if (buf.Length >= 512) { discard=true; buf.Clear(); }
                    else buf.Append(c);
                }
            }
        }
    }

    internal sealed class LinkReport {
        public int Handle, Type;
        public string Mac;
        public static LinkReport Parse(string line) {
            Match m=Regex.Match(line,@"^\+VCRLINK:([0-9]{1,4}),([0-9a-fA-F]{12}),([01])$");
            if(!m.Success) return null;
            return new LinkReport { Handle=Int32.Parse(m.Groups[1].Value,CultureInfo.InvariantCulture),
                Mac=m.Groups[2].Value.ToUpperInvariant(), Type=Int32.Parse(m.Groups[3].Value,CultureInfo.InvariantCulture) };
        }
        public bool Matches(string mac,int type) {
            return String.Equals(Mac,mac,StringComparison.OrdinalIgnoreCase) && Type==type;
        }
    }

    internal static class Program {
        [STAThread] static void Main(string[] args) {
            if((args.Length==2 && (args[0]=="--form-preview" || args[0]=="--arm-preview" ||
                args[0]=="--debug-preview" || args[0]=="--disconnect-preview" || args[0]=="--message-preview")) ||
                ((args.Length==2 || args.Length==3) && args[0]=="--flash-preview")) {
                Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);
                Form preview;
                if(args[0]=="--debug-preview") preview=MainForm.CreateDebugConfirmation();
                else if(args[0]=="--arm-preview") preview=MainForm.CreateArmConfirmation();
                else if(args[0]=="--disconnect-preview") preview=MainForm.CreateDisconnectNotice();
                else if(args[0]=="--message-preview") preview=MainForm.CreateMessageNotice("提示","请选择Dongle串口。");
                else {
                    var main=new MainForm();
                    if(args[0]=="--form-preview")main.ShowTestTab();
                    else if(args.Length==3)main.PreviewFirmware(args[2]);
                    preview=main;
                }
                using(Form form=preview) {
                    CreatePreviewHandles(form);
                    form.PerformLayout();
                    using(var bmp=new Bitmap(form.Width,form.Height)) {
                        form.DrawToBitmap(bmp,new Rectangle(0,0,bmp.Width,bmp.Height));
                        bmp.Save(args[1],System.Drawing.Imaging.ImageFormat.Png);
                    }
                }
                return;
            }
            if(args.Length==3 && args[0]=="--remote-preview") {
                using(var remote=new RemoteKeyPanel()) {
                    uint mask=UInt32.Parse(args[2],NumberStyles.HexNumber,CultureInfo.InvariantCulture);
                    remote.SavePreview(args[1],mask);
                }
                return;
            }
            if(args.Length==3 && args[0]=="--decode-test") {
                try {
                    double[] samples;
                    var m=AudioMetrics.Decode("VCRSbcDecode.exe",Path.GetFullPath(args[1]),Path.GetFullPath(args[2]),out samples);
                    Console.WriteLine(String.Format(CultureInfo.InvariantCulture,"PCM samples={0}, frequency={1:F2} Hz, RMS={2:F2} dBFS, SNR={3:F2} dB, THD={4:F2}%",samples.Length,m.Frequency,m.Amplitude,m.Snr,m.Thd));
                } catch(Exception ex) {Console.Error.WriteLine(ex.Message);Environment.ExitCode=1;}
                return;
            }
            if (args.Length != 0 && args[0] == "--self-test") {
                try { SelfTest(); }
                catch(Exception ex) { Console.Error.WriteLine(ex.GetType().FullName+": "+ex.Message); Environment.ExitCode=1; }
                return;
            }
            Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new MainForm());
        }
        static void CreatePreviewHandles(Control control) {
            // Realize the control tree without showing or activating a window.
            if(control.Handle==IntPtr.Zero)return;
            foreach(Control child in control.Controls) CreatePreviewHandles(child);
        }
        static void Require(bool value,string name=null) {
            if(!value)throw new Exception(name==null?"Protocol test failed":name+" test failed");
        }
        static void SelfTest() {
            var a = Advertisement.Parse("+ADVINFO:112233AABBCC,0,-54,0201060C09476568756152656D6F7465");
            Require(a != null && a.Name == "GehuaRemote" && a.Rssi == -54 && a.Mac == "112233AABBCC");
            Require(Advertisement.Parse("+ADVINFO:112233AABBCC,1,-30,020106") != null);
            Require(Advertisement.Parse("+ADVINFO:112233AABBCC,2,-30") == null);
            Require(Advertisement.Parse("+ADVINFO:112233AABBCC,0,-300") == null);
            Require(Advertisement.Parse("+ADVINFO:112233AABBCC,0,-30,0909AA") == null);
            var link=LinkReport.Parse("+VCRLINK:0,112233aabbcc,0");
            Require(link!=null && link.Handle==0 && link.Matches("112233AABBCC",0));
            Require(!link.Matches("112233AABBCC",1) && !link.Matches("112233AABBCD",0));
            Require(LinkReport.Parse("+VCRLINK:0,112233AABBCC,2")==null);
            var list = new List<string>(); var buffer = new LineBuffer();
            buffer.Feed("\r\n+VCRFT:1,BR",list.Add); buffer.Feed("1601A01,SCAN_LINK\r\nOK\r\n",list.Add);
            Require(list.Count==2 && list[0]=="+VCRFT:1,BR1601A01,SCAN_LINK" && list[1]=="OK");
            Require(MainForm.ReadDongleVersion("+VCRFTVER:202612231741")=="202612231741" &&
                MainForm.ReadDongleVersion("+VCRFTVER:202602301741")==null &&
                MainForm.ReadDongleVersion("+VCRFTVER:2026122317410")==null &&
                MainForm.ReadDongleVersion("+VCRFT:2,BR1601A01,FACTORY")==null,"Dongle firmware version");
            buffer.Feed(new string('x',600)+"\rOK\r",list.Add); Require(list.Count==3 && list[2]=="OK");
            var wire=new WireBuffer();var packets=new List<byte[]>();
            byte[] header=Encoding.ASCII.GetBytes("\r\nDATA:0000,004,");
            var frame=new List<byte>(header);frame.AddRange(new byte[]{0xF7,13,10,0});frame.AddRange(Encoding.ASCII.GetBytes("\r\nOK\r\n"));
            byte[] all=frame.ToArray();foreach(byte x in all)wire.Feed(new[]{x},1,list.Add,delegate(int h,byte[] v){Require(h==0);packets.Add(v);});
            Require(packets.Count==1 && packets[0][0]==0xF7 && packets[0][1]==13 && packets[0][2]==10 && list[list.Count-1]=="OK");
            string arm=MainForm.ArmFailure(new byte[]{0xF7,0x56,0x46,0xFF,1,0x42,0,0,0,0,0,0,4,0});
            Require(arm.Contains("未识别左方向K8") && arm.Contains("红外忙") && arm.Contains("00000000/00040000") && !arm.Contains("未识别菜单K18"));
            Require(MainForm.ArmFailure(new byte[]{0xF7,0x56,0x46,0xFF,1}).Contains("旧固件"));
            var signal=new double[48000];for(int i=0;i<signal.Length;i++)signal[i]=0.25*Math.Sin(2*Math.PI*1000*i/16000);
            var metric=AudioMetrics.Analyze(signal);Require(Math.Abs(metric.Frequency-1000)<1 && metric.Snr>40 && metric.Thd<0.1);
            var voice=new VoiceCapture();voice.Feed(Encoding.ASCII.GetBytes("START"));
            var pkt=new byte[76];pkt[8]=0x9c;pkt[9]=0x31;pkt[10]=0x1e;pkt[11]=0x47;
            pkt[3]=1;pkt[7]=8;voice.Feed(pkt);
            pkt[3]=3;pkt[7]=24;voice.Feed(pkt);
            pkt[3]=4;pkt[7]=32;pkt[11]^=1;voice.Feed(pkt);
            voice.Feed(Encoding.ASCII.GetBytes("AUDIOEND"));
            Require(voice.Ended && voice.Received==2 && voice.Lost==2 && voice.Invalid==1 && voice.Loss==50);
            foreach(bool legacySn in new[]{false,true}) {
                var multi=new VoiceCapture();
                multi.Feed(Encoding.ASCII.GetBytes("START"));
                var packet=new byte[212];
                for(int offset=8;offset<packet.Length;offset+=68) {
                    packet[offset]=0x9c;packet[offset+1]=0x31;packet[offset+2]=0x1e;packet[offset+3]=0x47;
                }
                multi.Feed(packet);
                packet[3]=(byte)(legacySn?3:1);packet[7]=24;multi.Feed(packet);
                packet[3]=(byte)(legacySn?9:3);packet[7]=72;multi.Feed(packet);
                Require(multi.Received==9 && multi.Lost==3 && multi.Invalid==0,"Voice packet/frame sequence compatibility");
            }
            string book=Path.Combine(Path.GetTempPath(),"VCR_"+Guid.NewGuid().ToString("N")+".xlsx");try {
                XlsxExport.Save(book,new[]{new[]{"ICCID","FailedItems"},new[]{"89860412345678901234","MIC 1 kHz 测试 (FAIL)"}});
                using(var zip=System.IO.Compression.ZipFile.OpenRead(book))using(var rd=new StreamReader(zip.GetEntry("xl/worksheets/sheet1.xml").Open())){string xml=rd.ReadToEnd();Require(xml.Contains("89860412345678901234") && xml.Contains("MIC 1 kHz 测试 (FAIL)") && xml.Contains("inlineStr") && xml.Contains("min=\"9\""));var doc=new System.Xml.XmlDocument();doc.LoadXml(xml);Require(doc.GetElementsByTagName("c","http://schemas.openxmlformats.org/spreadsheetml/2006/main").Count==4);}
            }finally{File.Delete(book);}
            using(var remote=new RemoteKeyPanel()){Require(remote.VerifyRegions());Require(remote.TestedMask==0);remote.TestedMask=0xffffffff;Require(remote.TestedMask==0x1fffffff);}
            string profile=Path.Combine(Path.GetTempPath(),"VCR_"+Guid.NewGuid().ToString("N"));
            try {
                using(var form=new MainForm(profile)) {
                    Require(form.Controls.Count>0);
                    Require(form.TestFirmwareTabs(),"Firmware tabs and import validation");
                    Require(form.TestDongleVersionReply(),"Dongle version reply status");
                    CreatePreviewHandles(form);
                    Require(form.TestToolbarLayout(),"Toolbar layout");
                    Require(form.TestContentSplitters(),"Splitter layout");
                    Require(form.TestAudioMetricFields(),"Audio metric fields");
                    Require(form.TestFactoryWithoutSmp());
                    Require(form.TestIrBridgeHandshake(),"IR send/receive workflow");
                }
                using(var form=new MainForm(profile)) Require(form.TestSelectedProjectOrder());
                using(var form=new MainForm(profile)) Require(form.TestCancelKeyTest(),"Cancel key test");
                using(var form=new MainForm(profile)) Require(form.TestRecordingDuration(),"Recording duration");
                using(var form=new MainForm(profile)) Require(form.TestVoiceDetails(),"Per-attempt voice details");
                using(var form=new MainForm(profile)) Require(form.TestScanConnectionAndAutoArm());
                using(var form=new MainForm(profile)) Require(form.TestPortNotice(),"Dongle port notice");
                using(var form=new MainForm(profile)) Require(form.TestConfirmedClose(),"Close confirmation");
                using(var form=new MainForm(profile)) Require(form.TestV04());
                using(var form=new MainForm(profile)) {
                    CreatePreviewHandles(form);
                    Require(form.TestModeProfiles());
                }
                using(var form=new MainForm(profile)) Require(form.TestSummaryExport(),"Summary export");
                using(var form=new MainForm(profile)) Require(form.TestExportRange(),"Export range");
                using(var form=new MainForm(profile)) Require(form.TestChipIdHistory(),"ChipID history");
            } finally {
                if(Directory.Exists(profile)) {
                    File.Delete(Path.Combine(profile,"station.ini"));
                    File.Delete(Path.Combine(profile,"station-mode2.ini"));
                    string testRecords=Path.Combine(profile,"records");
                    if(Directory.Exists(testRecords)) {
                        foreach(string entry in Directory.GetFiles(testRecords))File.Delete(entry);
                        Directory.Delete(testRecords);
                    }
                    Directory.Delete(profile);
                }
            }
            Console.WriteLine("Protocol, manual workflow, station and form tests passed.");
        }
    }

    internal sealed partial class MainForm : Form {
        const string UiFontFamily="Microsoft YaHei UI";
        const int DefaultDeviceColumnWidth=290;
        const int DividerWidth=10;
        const string ConfigureConnectionInterval="AT+CONNPARAM=8,8,0,800";
        const int DisconnectSeconds=6;
        readonly ComboBox ports = new ComboBox();
        readonly Button open = new Button(), refresh = new Button(), scan = new Button(), link = new Button(), export = new Button();
        readonly Label status = new Label();
        readonly ConnectionStatusIndicator connectionStatus = new ConnectionStatusIndicator();
        readonly ListView devices = new ListView();
        readonly ProjectListView results = new ProjectListView();
        readonly TextBox log = new TextBox();
        readonly Timer tick = new Timer();
        readonly System.Diagnostics.Stopwatch scanClock = new System.Diagnostics.Stopwatch();
        readonly Dictionary<string,Advertisement> seen = new Dictionary<string,Advertisement>();
        readonly Dictionary<int,ListViewItem> rows = new Dictionary<int,ListViewItem>();
        SerialPort port;
        WireBuffer buffer = new WireBuffer();
        bool ready, identity, scanning, connecting, failedAwaitReason, linkVerified, paired;
        string dongleVersion;
        bool closingAfterDisconnect;
        int handle = -1;
        int targetType = -1;
        DateTime deadline, linkEnd, disconnectEnd;
        string pending = "", target = "";
        public MainForm(string profileDirectory=null) {
            profileDirectory=profileDirectory??AppDomain.CurrentDomain.BaseDirectory;
            stationFile=Path.Combine(profileDirectory,"station.ini");
            recordDir=Path.Combine(profileDirectory,"records");
            Text="VCR_TestTool_V0.4("+BuildInfo.Timestamp+")"; MinimumSize=new Size(1080,720); Size=new Size(1340,820); StartPosition=FormStartPosition.CenterScreen;
            // Use the embedded multi-resolution Windows application icon.
            Icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath);
            Font=new Font(UiFontFamily,10); BackColor=Color.White;
            var root=new TableLayoutPanel {Dock=DockStyle.Fill, RowCount=3, ColumnCount=2, Padding=new Padding(10)};
            root.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
            root.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute,218));
            root.RowStyles.Add(new RowStyle(SizeType.Absolute,88));
            root.RowStyles.Add(new RowStyle(SizeType.Percent,100));
            root.RowStyles.Add(new RowStyle(SizeType.Absolute,25));
            var workArea=new SplitContainer {
                Dock=DockStyle.Fill, Margin=Padding.Empty,
                Size=new Size(1050,600), SplitterWidth=DividerWidth,
                Panel1MinSize=235, Panel2MinSize=540, SplitterDistance=DefaultDeviceColumnWidth-DividerWidth,
                AccessibleName="调整左侧栏与检测区的宽度"
            };
            workArea.Paint+=DrawSplitterGrip;
            root.Controls.Add(CreateToolbar(workArea),0,0);
            SetupList(devices,new[]{"MAC 地址","类型","RSSI","名称"},new[]{116,42,52,111});
            devices.SelectedIndexChanged+=delegate {UpdateControls();};
            SetupList(results,new[]{"检测项目","状态","实测结果"},new[]{166,78,460});
            results.CheckBoxes=true;
            results.MultiSelect=true;
            results.FullRowSelect=false;
            results.HideSelection=false;
            results.ShowItemToolTips=true;
            workArea.Panel1.Controls.Add(MakeLeftColumn());
            var testColumn=new TableLayoutPanel {Dock=DockStyle.Fill,ColumnCount=1,RowCount=2};
            testColumn.RowStyles.Add(new RowStyle(SizeType.Percent,100));
            testColumn.RowStyles.Add(new RowStyle(SizeType.Absolute,76));
            var resultPanel=new Panel {Dock=DockStyle.Fill,Margin=new Padding(0,0,4,0)};
            resultPanel.Controls.Add(results);InitAudioPanels(resultPanel);results.BringToFront();
            testColumn.Controls.Add(resultPanel,0,0);
            var remotePanel=new Panel {Dock=DockStyle.Fill,Margin=new Padding(3,0,0,0),BorderStyle=BorderStyle.FixedSingle};
            InitRemotePanel(remotePanel);
            root.Controls.Add(remotePanel,1,0);root.SetRowSpan(remotePanel,3);
            log.Dock=DockStyle.Fill;log.Multiline=true;log.ReadOnly=true;log.ScrollBars=ScrollBars.Vertical;log.Font=new Font("Consolas",9);
            testColumn.Controls.Add(log,0,1);
            workArea.Panel2.Controls.Add(testColumn);
            root.Controls.Add(workArea,0,1);
            status.Dock=DockStyle.Fill;status.TextAlign=ContentAlignment.MiddleLeft;status.AutoEllipsis=true;
            status.Text="未连接 Dongle";
            root.Controls.Add(status,0,2);
            InitMainTabs(root);
            workArea.SplitterDistance=DefaultDeviceColumnWidth-DividerWidth;
            results.ItemChecked+=delegate {UpdateControls();};
            results.SelectedIndexChanged+=delegate {UpdateControls();};
            tick.Interval=50; tick.Tick+=delegate { Poll(); UpdateReplayPosition(); }; tick.Start(); RefreshPorts(); UpdateControls();
            FormClosing+=OnMainClosing;
        }

        void OnMainClosing(object sender, FormClosingEventArgs e) {
            if(firmwareOperations!=null) {
                e.Cancel=true;
                RequestFirmwareStop();
                return;
            }
            if(closingAfterDisconnect) {
                e.Cancel=true;
                return;
            }
            if(port!=null && port.IsOpen && (scanning || connecting || handle>=0 || pending=="AT+SCAN=1")) {
                e.Cancel=true;
                using(var dialog=CreateDisconnectNotice()) {
                    if(ShowFactoryDialog(dialog)!=DialogResult.OK)return;
                }
                BeginClosing();
                return;
            }
            ClosePort();StopReplay();hints.Dispose();tick.Dispose();
        }

        void BeginClosing() {
            closingAfterDisconnect=true;
            Enabled=false;
            autoArmWaiting=false;
            autoArmBlocked=true;
            // Neither stopping the scan nor configuring the Dongle should start a link while closing.
            if(scanning || pending==ConfigureConnectionInterval)connecting=false;
            AbortFactory("关闭软件，已结束本轮厂测");
            StopReplay();
            status.Text="正在停止扫描并断开遥控器…";
        }

        bool AdvanceClose(DateTime now, Action<string> send) {
            if(pending!="" || connecting)return false;
            if(scanning)send("AT+SCAN=0");
            else if(handle<0)return true;
            else if(disconnectEnd==DateTime.MinValue)RequestDisconnect(now,send);
            else if(now>=disconnectEnd) {
                disconnectEnd=DateTime.MinValue;
                ReportCloseFailure("Dongle 未确认遥控器已断开，请重试关闭。");
            }
            return false;
        }

        void ReportCloseFailure(string message) {
            closingAfterDisconnect=false;
            Enabled=true;
            status.Text=message;
            WriteLog(message);
            UpdateControls();
        }
        void AddButton(FlowLayoutPanel p, Button b, string label, EventHandler action) { b.Text=label; b.AutoSize=true; b.Height=34; b.Click+=action; p.Controls.Add(b); }
        static void SetupList(ListView v,string[] titles,int[] widths) { v.Dock=DockStyle.Fill; v.View=View.Details; v.FullRowSelect=true; v.GridLines=true; v.MultiSelect=false; for(int i=0;i<titles.Length;i++) v.Columns.Add(titles[i],widths[i]); }
        void RefreshPorts() {
            string old=ports.Text;
            string[] names=SerialPort.GetPortNames();
            Array.Sort(names);
            updatingPortSelection=true;
            try {
                foreach(ComboBox selector in new[]{ports, firmwarePorts}) {
                    selector.Items.Clear();
                    selector.Items.AddRange(names);
                    if(selector.Items.Contains(old))selector.SelectedItem=old;
                    else if(names.Length==1)selector.SelectedIndex=0;
                }
            } finally {updatingPortSelection=false;}
        }
        void Set(int op,string state,string value) {
            var row=rows[op];
            var statusCell=row.SubItems[1];
            statusCell.Text=state;
            statusCell.BackColor=ProjectStatusColor(state);
            row.SubItems[2].Text=value;
            row.ToolTipText=value;
        }
        void WriteLog(string line) { if(log.TextLength>60000) log.Text=log.Text.Substring(log.TextLength-30000); log.AppendText(DateTime.Now.ToString("HH:mm:ss.fff")+"  "+line+Environment.NewLine); }
        static string ErrorDetail(Exception ex) { return ex.GetType().Name+"："+ex.Message+Environment.NewLine+ex.StackTrace; }
        void UpdateControls() {
            bool idle=pending=="" && !connecting && !factoryRunning && disconnectEnd==DateTime.MinValue;
            factory.Enabled=pending=="" && (factoryRunning ? step==0 && queuedTests.Count==0 :
                gattReady && idle && !autoArmWaiting && !needsReconnect && !editingTests &&
                cancelledKeyStartEnd==DateTime.MinValue && limits.Order().Length>0);
            factory.Text=factoryRunning?"结束厂测":"进入厂测";
            settings.Enabled=idle && !autoArmWaiting && !editingTests;
            history.Enabled=!factoryRunning;
            export.Enabled=!factoryRunning && File.Exists(Path.Combine(recordDir,"history.csv"));
            unlockTests.Enabled=idle && !scanning && !autoArmWaiting;
            testMode.Enabled=unlockTests.Enabled && !editingTests;
            editPassword.Enabled=unlockTests.Enabled && !editingTests;
            unlockTests.Text=editingTests?"取消编辑":"启用编辑";
            enabledTests.Enabled=saveTests.Enabled=unlockTests.Enabled && editingTests;
            resetHost.Enabled=CanResetHost;
            selectAllProjects.Enabled=results.Items.Count>0;
            selectAllProjects.Text=AllProjectsSelected?"取消全选":"全选";
            resetProjects.Enabled=HasProjectSelection;
            bool cancelKeys=factoryRunning && step==3;
            runTest.Enabled=cancelKeys || CanStartSelectedTests();
            string runLabel=cancelKeys?"取消按键测试":"开始所选测试";
            if(runTest.Text!=runLabel) {
                runTest.Text=runLabel;
                hints.SetToolTip(runTest,cancelKeys?"停止本次按键计数并保留进度，停止后续排队项目。":
                    "直接勾选，或按住 Ctrl / Shift 点击项目名称。所选项目按列表顺序执行。");
            }
            audioPanel.Visible=Array.IndexOf(limits.Order(),8)>=0;
            toneTestButton.Enabled=recordButton.Enabled=CanStartManualTest(8);
            stopButton.Enabled=replayActive || (step==8 && !voiceStopRequested && !voiceStopSent);
            replayButton.Enabled=step!=8 && waveView.HasRecording;
            resetVoiceButton.Enabled=step!=8;
            bool serial=port!=null && port.IsOpen; open.Text=serial?"关闭串口":"打开串口"; open.Enabled=!scanning && !connecting && handle<0 && pending.Length==0;
            ports.Enabled=!serial; refresh.Enabled=!serial; scan.Enabled=ready && idle && handle<0; scan.Text=scanning?"停止扫描":"扫描遥控器";
            bool targetSelected=devices.SelectedItems.Count==1 && ((Advertisement)devices.SelectedItems[0].Tag).Name=="GehuaRemote";
            link.Enabled=ready && idle && (handle>=0 || targetSelected);
            link.Text=handle>=0?"断开连接":"连接选中设备";
            connectionStatus.Text=paired?"已配对":gattReady?"已连接":connecting || linkVerified?"连接中":"未连接";
            connectionStatus.Tint=paired || gattReady?ProjectStatusColor("PASS"):Color.Empty;
            UpdateFirmwareSerialControls(serial);
        }
        void TogglePort() {
            if(port!=null) { ClosePort(); return; }
            if(ports.SelectedIndex<0) { using(var dialog=CreateMessageNotice("提示","请选择Dongle串口。")) ShowFactoryDialog(dialog); return; }
            try { port=new SerialPort(ports.Text,115200,Parity.None,8,StopBits.One); port.ReadTimeout=100; port.WriteTimeout=1000; port.Handshake=Handshake.None; port.Open(); port.DiscardInBuffer(); buffer=new WireBuffer(); status.Text="识别 Dongle…"; Send("AT+VCRFT?"); }
            catch(Exception ex) { status.Text=ex.Message; ClosePort(); }
        }
        void ClosePort() {
            if(firmwareOperations!=null)EndInterruptedFirmware(null);
            if(firmwareArmed) {
                firmwareArmed=firmwareProbeTriggered=firmwareAutoWait=false;
                firmwareProbeHighSamples=0;
                firmwareProgress.UpdateProgress("",0);
            }
            serialReconnecting=false;firmwareReconnectPort="";
            firmwareSupported=firmwareProbeReply=firmwareHighRate=false;
            if(factoryRunning)AbortFactory("串口已关闭");
            ResetAutoArm();
            gattReady=armed=linkVerified=paired=needsReconnect=rssiNeedsReconnect=false;
            if(port!=null) { try {port.Dispose();} catch {} port=null; }
            ready=identity=scanning=connecting=failedAwaitReason=false;
            dongleVersion=null;
            scanClock.Reset(); handle=-1; pending=""; disconnectEnd=DateTime.MinValue;
            if(closingAfterDisconnect)ReportCloseFailure("串口已关闭，无法确认 Dongle 已停止扫描或断开遥控器。");
            else { status.Text="未连接 Dongle"; UpdateControls(); }
        }
        void Send(string cmd) {
            if(pending.Length!=0 || port==null) return;
            try { pending=cmd; deadline=DateTime.UtcNow.AddSeconds(3); port.Write(cmd+"\r"); WriteLog("> "+cmd); }
            catch(Exception ex) { WriteLog(ErrorDetail(ex)); ClosePort(); }
            UpdateControls();
        }
        void StartScan() {
            if(scanning) { Send("AT+SCAN=0"); return; }
            ClearCurrentTests();
            seen.Clear();devices.Items.Clear();target="";
            Send("AT+SCAN=1");
        }
        void ToggleLink() {
            if(handle>=0) {
                RequestDisconnect(DateTime.UtcNow,Send);
                return;
            }
            ClearCurrentTests();
            var a=(Advertisement)devices.SelectedItems[0].Tag; target=a.Mac; targetType=a.Type;
            connecting=true;failedAwaitReason=false;linkEnd=DateTime.UtcNow.AddSeconds(25);
            if(scanning) {
                status.Text="正在停止扫描以连接 "+target;
                Send("AT+SCAN=0");
            } else {
                SetConnectionInterval();
            }
        }
        void RequestDisconnect(DateTime now, Action<string> send) {
            autoArmWaiting=false;
            autoArmBlocked=true;
            disconnectEnd=now.AddSeconds(DisconnectSeconds);
            send("AT+DISCONN="+handle.ToString("D4"));
        }
        void SetConnectionInterval() {
            status.Text="正在设置蓝牙连接间隔为 10 ms…";
            Send(ConfigureConnectionInterval);
        }
        void SendConnect() {
            status.Text="正在连接 "+target;
            linkEnd=DateTime.UtcNow.AddSeconds(25);
            Send("AT+CONNECT="+targetType+","+target);
        }
        void Poll() {
            DateTime now=DateTime.UtcNow;
            if(port==null) {
                if(serialReconnecting)PollSerialReconnect(now);
                return;
            }
            if(!port.IsOpen) {
                if(!TryRecoverSerial(new IOException("串口句柄已失效")))ClosePort();
                return;
            }
            byte[] incoming=null;int received=0;
            try { if(port.BytesToRead>0) { incoming=new byte[Math.Min(port.BytesToRead,8192)]; received=port.Read(incoming,0,incoming.Length); } }
            catch(Exception ex) {
                if(TryRecoverSerial(ex))return;
                WriteLog(ErrorDetail(ex)); ClosePort(); return;
            }
            try { if(received>0)buffer.Feed(incoming,received,OnLine,OnPacket); }
            catch(Exception ex) { WriteLog(ErrorDetail(ex)); ClosePort(); return; }
            if(port==null)return;
            if(firmwareOperations!=null) {
                PollFirmwareTimeout(now);
                return;
            }
            if(pending==FirmwareProbe && now>=deadline) {
                pending="";
                UpdateControls();
                return;
            }
            if(firmwareArmed) {
                if(pending.Length!=0 && now>deadline) LoseArmedPort(new IOException("等待探针状态应答超时"));
                else PollArmedFirmware(now);
                return;
            }
            if(pending.Length!=0 && now>deadline) { WriteLog("命令超时: "+pending+"，串口关闭，避免重试误判"); ClosePort(); return; }
            if(connecting && now>linkEnd) { WriteLog("等待链路事件超时；请重启 Dongle"); connecting=false; ClosePort(); return; }
            if(closingAfterDisconnect) {
                if(AdvanceClose(now,Send)) {
                    closingAfterDisconnect=false;
                    Close();
                }
                return;
            }
            if(disconnectEnd!=DateTime.MinValue && now>=disconnectEnd) {
                disconnectEnd=DateTime.MinValue;
                status.Text="Dongle 未确认遥控器已断开，请重试。";
                UpdateControls();
            }
            PollCancelledKeyStart(now);
            PollFactory();
            PollAutoArm(now);
            PollScan(scanClock.Elapsed);
        }
        void PollScan(TimeSpan elapsed) {
            if(!scanning || pending.Length!=0)return;
            int scanSeconds=limits.ScanSeconds;
            int elapsedSeconds=(int)Math.Min(Math.Floor(elapsed.TotalSeconds),scanSeconds);
            string progress="正在扫描 "+elapsedSeconds+"/"+scanSeconds+" 秒";
            if(status.Text!=progress)status.Text=progress;
            if(elapsedSeconds==scanSeconds)Send("AT+SCAN=0");
        }
        internal static string ReadDongleVersion(string line) {
            const string prefix="+VCRFTVER:";
            if(!line.StartsWith(prefix,StringComparison.Ordinal) || line.Length!=prefix.Length+12)return null;
            string version=line.Substring(prefix.Length);
            DateTime timestamp;
            return DateTime.TryParseExact(version,"yyyyMMddHHmm",CultureInfo.InvariantCulture,
                DateTimeStyles.None,out timestamp)?version:null;
        }

        internal bool TestDongleVersionReply() {
            ready=identity=false; dongleVersion=null; pending="AT+VCRFT?"; status.Text="";
            OnLine("+VCRFT:2,BR1601A01,FACTORY");
            OnLine("+VCRFTVER:202612231746");
            OnLine("OK");
            bool ok=ready && dongleVersion=="202612231746" &&
                status.Text=="Dongle 已识别：BR1601A01 / 协议 2 / 固件 202612231746";
            if(ok) {
                ready=identity=false; dongleVersion=null; pending="AT+VCRFT?"; status.Text="";
                OnLine("+VCRFT:2,BR1601A01,FACTORY");
                OnLine("OK");
                ok=ready && dongleVersion==null &&
                    status.Text=="Dongle 已识别：BR1601A01 / 协议 2 / 固件版本未上报";
            }
            ClosePort();
            return ok;
        }

        void OnLine(string line) {
            if(HandleFirmwareLine(line))return;
            if(!line.StartsWith("+ADVINFO:")) WriteLog("< "+line);
            if(pending=="AT+VCRFT?") {
                if(line=="+VCRFT:2,BR1601A01,FACTORY")identity=true;
                string version=ReadDongleVersion(line);
                if(version!=null)dongleVersion=version;
            }
            if(line=="OK" && pending.Length!=0) {
                string cmd=pending; pending=""; FactoryAck(cmd,true);
                if(cmd=="AT+VCRFT?") {
                    ready=identity;
                    status.Text=ready?"Dongle 已识别：BR1601A01 / 协议 2 / "+
                        (dongleVersion==null?"固件版本未上报":"固件 "+dongleVersion):"身份不匹配";
                    if(!ready) { ClosePort(); return; }
                    Send(FirmwareProbe);
                }
                if(cmd=="AT+SCAN=1") {
                    scanning=true;
                    scanClock.Restart();
                    if(!closingAfterDisconnect)PollScan(TimeSpan.Zero);
                }
                if(cmd=="AT+SCAN=0") {
                    scanning=false;
                    scanClock.Stop();
                    if(connecting)SetConnectionInterval();
                    else if(!closingAfterDisconnect)status.Text=seen.Count==0?"扫描结束，未发现 GehuaRemote":"扫描结束，请选择 GehuaRemote";
                }
                if(cmd==ConfigureConnectionInterval && connecting)SendConnect();
            } else if(line.StartsWith("ERROR:") && pending.Length!=0) {
                string cmd=pending; pending=""; status.Text=cmd+" / "+line; FactoryAck(cmd,false,line);
                if(cmd=="AT+VCRFT?") { ClosePort(); return; }
                if(cmd==ConfigureConnectionInterval) {
                    connecting=false;
                    if(!closingAfterDisconnect)status.Text="Dongle 无法设置 10 ms 连接间隔，连接未开始（"+line+"）";
                }
                if(cmd=="AT+SCAN=0" || cmd.StartsWith("AT+CONNECT=")) connecting=false;
                bool disconnect=cmd.StartsWith("AT+DISCONN=");
                if(disconnect)disconnectEnd=DateTime.MinValue;
                if(closingAfterDisconnect && ((cmd=="AT+SCAN=0" && scanning) || (disconnect && handle>=0)))
                    ReportCloseFailure("Dongle 拒绝停止扫描或断开遥控器，请重试关闭。");
            }
            if(scanning && line.StartsWith("+ADVINFO:")) {
                var a=Advertisement.Parse(line); if(a!=null) {
                    string key=a.Mac+":"+a.Type; Advertisement old;
                    if(seen.TryGetValue(key,out old) && a.Name=="") a.Name=old.Name;
                    if(a.Name=="GehuaRemote") {
                        seen[key]=a; ListViewItem row=devices.Items[key];
                        if(row==null) { row=new ListViewItem(new[]{a.Mac,a.Type.ToString(),a.Rssi.ToString(),a.Name}); row.Name=key; devices.Items.Add(row); }
                        row.Tag=a; row.SubItems[2].Text=a.Rssi.ToString();
                    }
                }
            }
            int n;
            LinkReport connected=LinkReport.Parse(line);
            if(connecting && connected!=null) {
                ResetAutoArm();
                handle=connected.Handle; connecting=false; gattReady=armed=linkVerified=paired=needsReconnect=rssiNeedsReconnect=false;
                if(connected.Matches(target,targetType)) { linkVerified=true;
                    status.Text="已复核 "+target+(targetType==0?" / public":" / random，非烧录 MAC")+"；等待 GATT 订阅";
                }
                else status.Text="目标 MAC 不匹配，请断开连接";
            }
            if(line.StartsWith("+VCRDOWN:") && Int32.TryParse(line.Substring(9),out n)) {
                if(handle==n) { if(factoryRunning)AbortFactory("BLE disconnected"); ResetAutoArm();gattReady=armed=linkVerified=paired=needsReconnect=rssiNeedsReconnect=false; handle=-1; disconnectEnd=DateTime.MinValue; status.Text="BLE 已断开"; }
                else if(connecting) { connecting=false; failedAwaitReason=true; status.Text="未建立链路即断开"; }
            }
            if(failedAwaitReason && Regex.IsMatch(line,@"^\+VCRREASON:[0-9a-fA-F]{2}$")) {
                status.Text="连接失败，HCI 0x"+line.Substring(11).ToUpperInvariant(); failedAwaitReason=false;
            }
            FactoryLine(line); if(line=="IM_CTO" && connecting) { connecting=false; status.Text="连接超时"; }
            UpdateControls();
        }

        internal bool TestPortNotice() {
            using(var dialog=CreateMessageNotice("提示","请选择Dongle串口。")) {
                var text=FindControl(dialog,delegate(Control c){return c is Label && c.Text=="请选择Dongle串口。";});
                var ok=FindControl(dialog,delegate(Control c){return c is Button && c.Text=="确定";});
                return dialog.Font.Size==12F && text!=null && ok!=null;
            }
        }
        static Control FindControl(Control root,Predicate<Control> match) {
            foreach(Control child in root.Controls) {
                if(match(child))return child;
                var found=FindControl(child,match);
                if(found!=null)return found;
            }
            return null;
        }
        internal bool TestConfirmedClose() {
            using(var dialog=CreateDisconnectNotice()) {
                var confirm=(Button)dialog.AcceptButton;
                var cancel=(Button)dialog.CancelButton;
                if(confirm.Text!="确认关闭" || confirm.DialogResult!=DialogResult.OK ||
                    cancel.Text!="取消" || cancel.DialogResult!=DialogResult.Cancel ||
                    TextRenderer.MeasureText(confirm.Text,confirm.Font).Width>confirm.ClientSize.Width ||
                    TextRenderer.MeasureText(cancel.Text,cancel.Font).Width>cancel.ClientSize.Width)return false;
            }
            DateTime now=DateTime.UtcNow;
            var sent=new List<string>();
            Action<string> send=delegate(string command) {sent.Add(command);pending=command;};

            pending="AT+SCAN=1";
            BeginClosing();
            if(AdvanceClose(now,send) || sent.Count!=0)return false;
            OnLine("OK");
            if(AdvanceClose(now,send) || sent.Count!=1 || sent[0]!="AT+SCAN=0")return false;
            OnLine("OK");
            if(!AdvanceClose(now,send))return false;

            scanning=connecting=true;
            pending="AT+SCAN=0";
            BeginClosing();
            OnLine("OK");
            if(connecting || !AdvanceClose(now,send) || sent.Count!=1)return false;

            target="112233AABBCC";targetType=0;connecting=true;
            pending="AT+CONNECT=0,112233AABBCC";
            BeginClosing();
            OnLine("OK");
            if(AdvanceClose(now,send) || sent.Count!=1)return false;
            OnLine("+VCRLINK:0,112233AABBCC,0");
            if(AdvanceClose(now,send) || sent.Count!=2 || sent[1]!="AT+DISCONN=0000")return false;
            OnLine("OK");
            OnLine("+VCRDOWN:1");
            if(AdvanceClose(now.AddSeconds(1),send) || sent.Count!=2)return false;
            OnLine("+VCRDOWN:0");
            if(!AdvanceClose(now.AddSeconds(1),send))return false;

            handle=0;
            BeginClosing();
            AdvanceClose(now,send);
            OnLine("OK");
            if(AdvanceClose(now.AddSeconds(DisconnectSeconds),send) || closingAfterDisconnect || !Enabled || handle!=0)return false;
            BeginClosing();
            AdvanceClose(now,send);
            OnLine("ERROR:1");
            return !closingAfterDisconnect && Enabled && handle==0 && disconnectEnd==DateTime.MinValue;
        }

        static string Quote(string text) { return "\""+text.Replace("\"","\"\"")+"\""; }
        void Export() {
            List<string[]> history;
            try { history=ReadHistory(); }
            catch(Exception ex) { MessageBox.Show(this,"历史记录读取失败："+ex.Message); return; }
            if(history.Count==0) { MessageBox.Show(this,"暂无可导出的记录。"); return; }
            DateTime from,to;
            List<string[]> selected;
            while(true) {
                if(!PromptExportRange(history,out from,out to)) return;
                selected=FilterHistoryByRange(history,from,to);
                if(selected.Count>0) break;
                MessageBox.Show(this,"所选时间范围内没有可导出的记录，请重新选择。");
            }
            string range=from.ToString("yyyyMMdd_HHmmss",CultureInfo.InvariantCulture)+"_"+
                to.ToString("yyyyMMdd_HHmmss",CultureInfo.InvariantCulture);
            using(var dialog=new SaveFileDialog {Filter="Excel (*.xlsx)|*.xlsx",FileName="VCR_history_"+range+".xlsx"}) {
                if(dialog.ShowDialog(this)!=DialogResult.OK) return;
                try {
                    XlsxExport.Save(dialog.FileName,WithExportHeader(selected));
                } catch(Exception ex) { MessageBox.Show(this,ex.Message); }
            }
        }
    }
}
