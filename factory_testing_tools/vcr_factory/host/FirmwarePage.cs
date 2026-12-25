using System;
using System.Drawing;
using System.Globalization;
using System.Collections.Generic;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace VcrFactory {
    internal sealed class FirmwareImageException : IOException {
        public readonly uint Mask;
        public FirmwareImageException(string message,uint mask=1u) : base(message) {Mask=mask;}
    }

    internal sealed class FactoryFirmware {
        const uint BootStart=0x01000000, AppStart=0x01004000, AppEnd=0x0103B000;
        const int MaxFileSize=2*1024*1024;
        public string Version { get; private set; }
        public int DataBytes { get; private set; }
        public string Sha256 { get; private set; }
        byte[] flashData;
        bool[] flashPresent;

        public static FactoryFirmware Read(string path) {
            using(var stream=File.OpenRead(path)) {
                if(stream.Length>MaxFileSize)throw new FirmwareImageException("HEX 文件超过 2 MiB。");
                using(var hash=System.Security.Cryptography.SHA256.Create()) {
                    string digest=BitConverter.ToString(hash.ComputeHash(stream)).Replace("-","");
                    stream.Position=0;
                    using(var reader=new StreamReader(stream)) {
                        FactoryFirmware firmware=Parse(reader);
                        firmware.Sha256=digest;
                        return firmware;
                    }
                }
            }
        }

        internal static FactoryFirmware Parse(TextReader reader) {
            var flash=new byte[AppEnd-BootStart];
            var present=new bool[flash.Length];
            for(int i=0;i<flash.Length;i++)flash[i]=0xFF;
            uint baseAddress=0;
            int lineNumber=0, dataBytes=0;
            bool end=false;
            string raw;
            while((raw=reader.ReadLine())!=null) {
                lineNumber++;
                string line=raw.Trim();
                if(line.Length==0)continue;
                if(end)throw Error(lineNumber,"结束记录后仍有数据");
                byte[] record=ReadRecord(line,lineNumber);
                int length=record[0], offset=(record[1]<<8)|record[2], type=record[3];
                switch(type) {
                    case 0:
                        if(offset+length>0x10000)throw Error(lineNumber,"数据记录跨越地址段",2);
                        ulong address=(ulong)baseAddress+(uint)offset;
                        if(address<BootStart || address+(uint)length>AppEnd)
                            throw Error(lineNumber,"数据超出 Bootloader / APP1 区间",2);
                        int start=(int)(address-BootStart);
                        for(int i=0;i<length;i++) {
                            if(present[start+i])throw Error(lineNumber,"固件地址重复",2);
                            flash[start+i]=record[4+i];
                            present[start+i]=true;
                        }
                        dataBytes+=length;
                        break;
                    case 1:
                        RequireRecord(lineNumber,offset,length,0);
                        end=true;
                        break;
                    case 2:
                    case 4:
                        RequireRecord(lineNumber,offset,length,2);
                        baseAddress=((uint)record[4]<<8 | record[5])<<(type==2?4:16);
                        break;
                    case 3:
                    case 5:
                        RequireRecord(lineNumber,offset,length,4);
                        break;
                    default:
                        throw Error(lineNumber,"不支持的 HEX 记录类型");
                }
            }
            if(!end)throw new FirmwareImageException("HEX 缺少结束记录。");
            CheckVector(flash,present,BootStart,AppStart,"Bootloader");
            CheckVector(flash,present,AppStart,AppEnd,"APP1");
            string app=Encoding.ASCII.GetString(flash,(int)(AppStart-BootStart),(int)(AppEnd-AppStart));
            string version=null;
            foreach(Match match in Regex.Matches(app,@"fw:([0-9]{8})\r?\n")) {
                string current=match.Groups[1].Value;
                if(version!=null && current!=version)
                    throw new FirmwareImageException("APP1 中的软件版本不一致。",4);
                version=current;
            }
            if(version==null)throw new FirmwareImageException("APP1 中未找到八位软件版本。",4);
            return new FactoryFirmware {Version=version, DataBytes=dataBytes,flashData=flash,flashPresent=present};
        }

        internal List<FirmwareOperation> Operations() {
            const int sector=4096,page=1024;
            var operations=new List<FirmwareOperation> {
                new FirmwareOperation('B',0),new FirmwareOperation('E',BootStart)
            };
            var sectors=new List<int>();
            int bootSize=(int)(AppStart-BootStart);
            // APP1 first. Leave the Bootloader vector sector until the other Boot sectors are valid.
            for(int i=bootSize;i<flashData.Length;i+=sector)
                if(Array.IndexOf(flashPresent,true,i,sector)>=0)sectors.Add(i);
            for(int i=bootSize-sector;i>=0;i-=sector)
                if(Array.IndexOf(flashPresent,true,i,sector)>=0)sectors.Add(i);
            foreach(int offset in sectors) {
                for(int i=offset;i<offset+sector;i+=page) {
                    if(Array.IndexOf(flashPresent,true,i,page)<0)continue;
                    operations.Add(new FirmwareOperation('P',BootStart+(uint)i,flashData,i,page));
                }
            }
            int span=(Array.LastIndexOf(flashPresent,true)+sector)&~(sector-1);
            operations.Add(FirmwareOperation.VerifyImage(BootStart,flashData,span));
            operations.Add(new FirmwareOperation('F',0));
            return operations;
        }

        static byte[] ReadRecord(string line,int number) {
            if(line.Length<11 || line.Length>521 || line[0]!=':' || line.Length%2==0)
                throw Error(number,"HEX 记录格式无效");
            var record=new byte[(line.Length-1)/2];
            int sum=0;
            for(int i=0;i<record.Length;i++) {
                if(!Byte.TryParse(line.Substring(1+i*2,2),NumberStyles.AllowHexSpecifier,
                    CultureInfo.InvariantCulture,out record[i]))throw Error(number,"存在无效的十六进制字符");
                sum+=record[i];
            }
            if(record.Length!=record[0]+5 || (sum&255)!=0)
                throw Error(number,"记录长度或校验和错误");
            return record;
        }

        static void RequireRecord(int line,int offset,int length,int expected) {
            if(offset!=0 || length!=expected)throw Error(line,"控制记录地址或长度无效");
        }

        static FirmwareImageException Error(int line,string message,uint mask=1u) {
            return new FirmwareImageException("第 "+line+" 行 "+message+"。",mask);
        }

        static void CheckVector(byte[] flash,bool[] present,uint start,uint end,string name) {
            int offset=(int)(start-BootStart);
            for(int i=0;i<8;i++)
                if(!present[offset+i])throw new FirmwareImageException(name+" 缺少起始向量表。",2);
            uint stack=ReadWord(flash,offset), reset=ReadWord(flash,offset+4);
            uint entry=reset&~1u;
            if(stack<0x20000000 || stack>0x2000C000 || (stack&3)!=0 ||
                (reset&1)==0 || entry<start || entry>=end-1 ||
                !present[(int)(entry-BootStart)] || !present[(int)(entry-BootStart)+1])
                throw new FirmwareImageException(name+" 的栈指针或复位入口无效。",2);
        }

        static uint ReadWord(byte[] bytes,int offset) {
            return (uint)bytes[offset] | (uint)bytes[offset+1]<<8 |
                (uint)bytes[offset+2]<<16 | (uint)bytes[offset+3]<<24;
        }
    }

    internal sealed class FirmwareProgressBar : Control {
        public string Stage {get; private set;}
        public int Percent {get; private set;}

        public FirmwareProgressBar() {
            SetStyle(ControlStyles.UserPaint|ControlStyles.AllPaintingInWmPaint|
                ControlStyles.OptimizedDoubleBuffer|ControlStyles.ResizeRedraw,true);
            AccessibleRole=AccessibleRole.ProgressBar;
            AccessibleName="烧录进度";
            UpdateProgress("",0);
        }

        public void UpdateProgress(string stage,int percent) {
            Stage=stage;
            Percent=percent;
            Text=stage.Length==0?percent+"%":stage+"  "+percent+"%";
            Invalidate();
        }

        protected override void OnPaint(PaintEventArgs e) {
            var track=new Rectangle(0,0,Width-1,Height-1);
            if(track.Width<2 || track.Height<2)return;
            e.Graphics.FillRectangle(SystemBrushes.Control,track);
            e.Graphics.DrawRectangle(SystemPens.ControlDark,track);
            var fill=new Rectangle(1,1,(Width-2)*Percent/100,Height-2);
            using(var brush=new SolidBrush(Color.FromArgb(16,111,54)))e.Graphics.FillRectangle(brush,fill);
            const TextFormatFlags flags=TextFormatFlags.HorizontalCenter|TextFormatFlags.VerticalCenter|
                TextFormatFlags.SingleLine|TextFormatFlags.EndEllipsis|TextFormatFlags.PreserveGraphicsClipping;
            TextRenderer.DrawText(e.Graphics,Text,Font,track,SystemColors.ControlText,flags);
            var state=e.Graphics.Save();
            e.Graphics.SetClip(fill,System.Drawing.Drawing2D.CombineMode.Intersect);
            TextRenderer.DrawText(e.Graphics,Text,Font,track,Color.White,flags);
            e.Graphics.Restore(state);
        }
    }

    internal partial class MainForm {
        readonly TabControl mainTabs=new TabControl {Dock=DockStyle.Fill};
        readonly TabPage firmwareTab=new TabPage("固件烧录"), testTab=new TabPage("测试");
        readonly ComboBox firmwarePorts=new ComboBox {DropDownStyle=ComboBoxStyle.DropDownList,Width=100};
        readonly Button firmwareOpen=new Button(), firmwareRefresh=new Button();
        readonly TextBox firmwarePath=new TextBox {ReadOnly=true,Dock=DockStyle.Fill};
        readonly TextBox firmwareVersion=new TextBox {ReadOnly=true,Width=130};
        readonly Button firmwareClear=new Button {Text="清除",AutoSize=true};
        readonly Button firmwareStart=new Button {Text="开始下载",AutoSize=true,Enabled=false};
        readonly Button firmwareBrowse=new Button {Text="浏览…",AutoSize=true,Margin=new Padding(4,0,0,0)};
        readonly Button firmwareStop=new Button {Text="停止",AutoSize=true,Enabled=false};
        readonly Button firmwareReset=new Button {Text="重置",AutoSize=true,Enabled=false};
        readonly TextBox firmwareDetailView=new TextBox {ReadOnly=true,Multiline=true,Dock=DockStyle.Top,
            Height=290,Margin=new Padding(3,12,3,3),
            ScrollBars=ScrollBars.Vertical,Visible=false,AccessibleName="烧录详情"};
        readonly Label firmwareStatus=new Label {Dock=DockStyle.Fill,TextAlign=ContentAlignment.MiddleLeft,AutoEllipsis=true};
        readonly Label firmwareValidation=new Label {AutoSize=true,MaximumSize=new Size(640,0)};
        readonly FirmwareProgressBar firmwareProgress=new FirmwareProgressBar {Dock=DockStyle.Fill};
        bool updatingPortSelection;

        void InitMainTabs(Control testContent) {
            firmwareTab.BackColor=testTab.BackColor=Color.White;
            firmwareTab.Controls.Add(CreateFirmwarePage());
            testTab.Controls.Add(testContent);
            mainTabs.TabPages.AddRange(new[]{firmwareTab,testTab});
            Controls.Add(mainTabs);
            mainTabs.SelectedTab=firmwareTab;
            ports.SelectedIndexChanged+=delegate {CopyPortSelection(ports,firmwarePorts);};
            firmwarePorts.SelectedIndexChanged+=delegate {CopyPortSelection(firmwarePorts,ports);};
        }

        internal void ShowTestTab() { mainTabs.SelectedTab=testTab; }

        Control CreateFirmwarePage() {
            var panel=new TableLayoutPanel {Dock=DockStyle.Fill,Padding=new Padding(10,14,10,10),
                ColumnCount=1,RowCount=5};
            panel.RowStyles.Add(new RowStyle(SizeType.Absolute,48));
            panel.RowStyles.Add(new RowStyle(SizeType.Absolute,144));
            panel.RowStyles.Add(new RowStyle(SizeType.Absolute,118));
            panel.RowStyles.Add(new RowStyle(SizeType.Percent,100));
            panel.RowStyles.Add(new RowStyle(SizeType.Absolute,25));

            var serial=new FlowLayoutPanel {Dock=DockStyle.Fill,WrapContents=false};
            serial.Controls.Add(new Label {Text="Dongle 串口",AutoSize=true,Margin=new Padding(0,10,6,0)});
            firmwarePorts.Margin=new Padding(0,6,8,0);
            serial.Controls.Add(firmwarePorts);
            AddButton(serial,firmwareRefresh,"刷新端口",delegate {RefreshPorts();});
            AddButton(serial,firmwareOpen,"打开串口",delegate {TogglePort();});
            panel.Controls.Add(serial,0,0);

            var fileGroup=new GroupBox {Text="文件选择",Dock=DockStyle.Fill,Padding=new Padding(10)};
            var fileTable=new TableLayoutPanel {Dock=DockStyle.Fill,ColumnCount=4,RowCount=3};
            fileTable.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute,85));
            fileTable.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
            fileTable.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            fileTable.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            fileTable.RowStyles.Add(new RowStyle(SizeType.Absolute,30));
            fileTable.RowStyles.Add(new RowStyle(SizeType.Absolute,30));
            fileTable.RowStyles.Add(new RowStyle(SizeType.Percent,100));
            fileTable.Controls.Add(FirmwareLabel("固件文件"),0,0);
            fileTable.Controls.Add(firmwarePath,1,0);
            firmwareBrowse.Click+=delegate {
                using(var dialog=new OpenFileDialog {Title="选择工厂合并 HEX",Filter="Intel HEX (*.hex)|*.hex",
                    CheckFileExists=true,RestoreDirectory=true}) {
                    if(dialog.ShowDialog(this)==DialogResult.OK)LoadFirmware(dialog.FileName);
                }
            };
            firmwareClear.Margin=new Padding(4,0,0,0);
            firmwareClear.Click+=delegate {LoadFirmware(null);};
            fileTable.Controls.Add(firmwareBrowse,2,0);
            fileTable.Controls.Add(firmwareClear,3,0);
            fileTable.Controls.Add(FirmwareLabel("软件版本"),0,1);
            fileTable.Controls.Add(firmwareVersion,1,1);
            fileTable.Controls.Add(firmwareValidation,1,2);
            fileTable.SetColumnSpan(firmwareValidation,3);
            fileGroup.Controls.Add(fileTable);
            panel.Controls.Add(fileGroup,0,1);

            var progressTable=new TableLayoutPanel {Dock=DockStyle.Fill,ColumnCount=2,RowCount=2};
            progressTable.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute,85));
            progressTable.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
            progressTable.RowStyles.Add(new RowStyle(SizeType.Absolute,34));
            progressTable.RowStyles.Add(new RowStyle(SizeType.Percent,100));
            progressTable.Controls.Add(FirmwareLabel("进度"),0,0);
            progressTable.Controls.Add(firmwareProgress,1,0);
            var actions=new FlowLayoutPanel {Dock=DockStyle.Fill,WrapContents=false};
            actions.Controls.AddRange(new Control[]{firmwareStart,firmwareStop,firmwareReset});
            firmwareStart.Click+=delegate {BeginFirmware();};
            firmwareStop.Click+=delegate {RequestFirmwareStop();};
            firmwareReset.Click+=delegate {ResetFirmwareResult();};
            progressTable.Controls.Add(actions,1,1);
            var download=new GroupBox {Text="下载",Dock=DockStyle.Fill,Padding=new Padding(10)};
            download.Controls.Add(progressTable);
            panel.Controls.Add(download,0,2);
            panel.Controls.Add(firmwareDetailView,0,3);
            firmwareStatus.Margin=Padding.Empty;
            panel.Controls.Add(firmwareStatus,0,4);
            LoadFirmware(null);
            return panel;
        }

        static Label FirmwareLabel(string text) {
            return new Label {Text=text,Dock=DockStyle.Fill,TextAlign=ContentAlignment.MiddleLeft};
        }

        void CopyPortSelection(ComboBox source,ComboBox target) {
            if(updatingPortSelection)return;
            updatingPortSelection=true;
            try { target.SelectedIndex=source.SelectedIndex; }
            finally {updatingPortSelection=false;}
        }

        void UpdateFirmwareSerialControls(bool serial) {
            bool downloading=firmwareOperations!=null;
            bool busy=downloading || firmwareArmed || serialReconnecting;
            firmwareOpen.Text=open.Text;
            firmwareOpen.Enabled=open.Enabled && !busy;
            firmwarePorts.Enabled=firmwareRefresh.Enabled=!serial && !busy;
            string versionText=dongleVersion==null?"固件版本未上报":"固件 "+dongleVersion;
            firmwareStatus.Text=!serial?
                (serialReconnecting?"串口瞬断，正在重连 Dongle…":"未连接 Dongle"):!ready?"正在识别 Dongle…":
                !firmwareSupported && pending!=FirmwareProbe?
                    "Dongle 已连接 · "+versionText+" · 请更新烧录固件":
                    "Dongle 已连接 · "+versionText;
            firmwareStart.Enabled=serial && firmwareSupported && importedFirmware!=null &&
                !busy && pending=="" && !scanning && !connecting && handle<0 && !factoryRunning;
            firmwareBrowse.Enabled=!busy;
            firmwareClear.Enabled=!busy && firmwarePath.TextLength>0;
            firmwareStop.Text=(firmwareArmed || firmwareAutoWait)?"取消等待":"停止";
            firmwareStop.Enabled=firmwareArmed || (downloading && !firmwareStopRequested && firmwareCurrent.Code!='F' && firmwareBaud!=FirmwareBaud.AwaitSlow);
            firmwareReset.Enabled=!busy && (firmwareProgress.Stage.Length!=0 || firmwareDetailView.TextLength!=0);
            testTab.Enabled=!busy;
        }

        void ResetFirmwareResult() {
            if(firmwareOperations!=null || firmwareArmed)return;
            firmwareProgress.UpdateProgress("",0);
            ShowFirmwareDetails("");
            UpdateFirmwareSerialControls(port!=null && port.IsOpen);
        }

        void LoadFirmware(string path) {
            firmwarePath.Text=path??"";
            firmwareVersion.Clear();
            importedFirmware=null;
            firmwareProgress.UpdateProgress("",0);
            ShowFirmwareDetails("");
            firmwareClear.Enabled=path!=null;
            firmwareValidation.ForeColor=SystemColors.ControlText;
            firmwareValidation.Text="";
            if(path==null) {
                UpdateFirmwareSerialControls(port!=null && port.IsOpen);
                return;
            }
            try {
                PresentFirmware(FactoryFirmware.Read(path));
            } catch(IOException ex) {
                ReportFirmwareError(ex);
            } catch(UnauthorizedAccessException ex) {
                ReportFirmwareError(ex);
            }
            UpdateFirmwareSerialControls(port!=null && port.IsOpen);
        }

        void ReportFirmwareError(Exception error) {
            firmwareValidation.ForeColor=Color.Firebrick;
            firmwareValidation.Text=error.Message;
            var imageError=error as FirmwareImageException;
            uint mask=imageError==null?1u:imageError.Mask;
            ShowFirmwareDetails(String.Format(CultureInfo.InvariantCulture,
                "固件导入失败\r\n失败掩码 0x{0:X8}\r\n{1}",mask,error.Message));
        }

        void ShowFirmwareDetails(string details) {
            firmwareDetailView.Text=details;
            firmwareDetailView.Visible=details.Length!=0;
        }

        void PresentFirmware(FactoryFirmware firmware) {
            importedFirmware=firmware;
            firmwareVersion.Text=firmware.Version;
            firmwareValidation.Text="文件校验通过 · "+firmware.DataBytes.ToString("N0")+" B";
        }

        internal void PreviewFirmware(string path) {
            firmwarePath.Text=Path.GetFullPath(path);
            firmwareClear.Enabled=true;
            PresentFirmware(FactoryFirmware.Read(path));
        }

        internal bool TestFirmwareTabs() {
            if(mainTabs.TabPages[0]!=firmwareTab || mainTabs.TabPages[1]!=testTab ||
                mainTabs.SelectedTab!=firmwareTab || firmwareStart.Enabled || firmwareValidation.Text!="" ||
                firmwareProgress.Text!="0%" || firmwareDetailView.Text!="")return false;
            firmwareProgress.UpdateProgress("写入固件",42);
            ShowFirmwareDetails("测试详情");
            if(firmwareProgress.Text!="写入固件  42%" || firmwareDetailView.Text!="测试详情")return false;
            ports.Items.Clear();
            firmwarePorts.Items.Clear();
            ports.Items.Add("COM101");
            firmwarePorts.Items.Add("COM101");
            firmwarePorts.SelectedIndex=0;
            if(ports.SelectedIndex!=0)return false;
            ports.SelectedIndex=-1;
            if(firmwarePorts.SelectedIndex!=-1)return false;
            const string hex=":020000040100F9\n:0A00000000C0002009000001704755\n"+
                ":0A40000000C00020094000017047D5\n:0C40100066773A30333038303030300AF8\n:00000001FF\n";
            var firmware=FactoryFirmware.Parse(new StringReader(hex));
            PresentFirmware(firmware);
            if(firmwareVersion.Text!="03080000" || firmware.DataBytes!=32 || firmwareStart.Enabled)return false;
            UpdateFirmwareSerialControls(false);
            if(!firmwareReset.Enabled)return false;
            ResetFirmwareResult();
            if(firmwareProgress.Text!="0%" || firmwareDetailView.TextLength!=0 || firmwareReset.Enabled ||
                importedFirmware!=firmware || firmwareVersion.Text!="03080000")return false;
            ready=true; firmwareSupported=true; pending=""; dongleVersion="202612231746";
            UpdateFirmwareSerialControls(true);
            if(firmwareStatus.Text!="Dongle 已连接 · 固件 202612231746" ||
                firmwareStatus.Dock!=DockStyle.Fill || firmwareStatus.TextAlign!=ContentAlignment.MiddleLeft ||
                !firmwareStart.Enabled)return false;
            BeginFirmware();
            if(!firmwareArmed || !firmwareAutoWait || firmwareProgress.Stage!="等待探针接触目标" || firmwareProgress.Percent!=0 ||
                firmwareStart.Enabled || !firmwareStop.Enabled || firmwareStop.Text!="取消等待" ||
                firmwareBrowse.Enabled || firmwareClear.Enabled || testTab.Enabled || firmwareReset.Enabled)return false;
            serialReconnecting=true;firmwareReconnectPort="COM101";
            UpdateFirmwareSerialControls(false);
            if(firmwareStatus.Text!="串口瞬断，正在重连 Dongle…" ||
                firmwarePorts.Enabled || firmwareRefresh.Enabled || firmwareOpen.Enabled ||
                firmwareBrowse.Enabled || firmwareClear.Enabled || testTab.Enabled ||
                firmwareStop.Text!="取消等待" || !firmwareStop.Enabled)return false;
            if(!CanReconnectIdle())return false;
            serialReconnecting=false;firmwareReconnectPort="";
            UpdateControls();
            if(!IsSerialPortLoss(new InvalidOperationException("closed")) || !IsSerialPortLoss(new UnauthorizedAccessException("denied")) ||
                !IsSerialPortLoss(new IOException("lost")) || IsSerialPortLoss(new FormatException("bad")))return false;
            if(!FirmwareConnectRetry(true,0x20) || FirmwareConnectRetry(false,0x20) ||
                FirmwareConnectRetry(true,0x40) || FirmwareConnectRetry(true,0))return false;
            firmwareArmed=false;
            firmwareCurrent=new FirmwareOperation('B',0);
            firmwareOperations=new List<FirmwareOperation>{firmwareCurrent};
            firmwareBaud=FirmwareBaud.AwaitSlow;
            firmwareProgress.UpdateProgress("连接目标并加载 Flash 算法",0);
            RetryFirmwareWait();
            if(!firmwareArmed || !firmwareAutoWait || firmwareOperations!=null || firmwareCurrent!=null ||
                firmwareBaud!=FirmwareBaud.Idle || firmwareProgress.Stage!="等待探针接触目标" || firmwareProgress.Percent!=0 ||
                firmwareStop.Text!="取消等待" || testTab.Enabled)return false;
            RequestFirmwareStop();
            if(firmwareArmed || firmwareAutoWait || firmwareProgress.Stage!="" || firmwareProgress.Percent!=0 ||
                !testTab.Enabled || firmwareStop.Text!="停止" || !TestFirmwareProbeWait())return false;
            firmwareSupported=false; dongleVersion=null;
            UpdateFirmwareSerialControls(true);
            if(firmwareStatus.Text!="Dongle 已连接 · 固件版本未上报 · 请更新烧录固件")return false;
            ready=false; UpdateFirmwareSerialControls(false);
            if(firmwareStatus.Text!="未连接 Dongle")return false;
            if(!TestFirmwareOperations(firmware))return false;
            foreach(string invalid in new[]{
                hex.Replace("00000001FF","00000001FE"),
                hex.Replace(":0A00000000C0002009000001704755\n",""),
                hex.Replace(":0C40100066773A30333038303030300AF8\n",""),
                hex.Replace(":00000001FF",":020000040103F6\n:01B00000004F\n:00000001FF")
            }) {
                try {
                    FactoryFirmware.Parse(new StringReader(invalid));
                    return false;
                } catch(FirmwareImageException) {}
            }
            LoadFirmware(null);
            ShowTestTab();
            return mainTabs.SelectedTab==testTab && firmwareVersion.Text.Length==0;
        }
    }
}
