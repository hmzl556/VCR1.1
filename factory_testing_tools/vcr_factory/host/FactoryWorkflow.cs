using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Media;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace VcrFactory {
    internal sealed partial class MainForm {
        const string VersionReadState="已读取";
        const int MicMinReceivedFrames=188;

        enum AudioField { Frequency, Amplitude, Snr, Thd, SampleRate, Loss, Received, Lost, Invalid }

        sealed class MicFailure {
            public readonly AudioField Field;
            public readonly string Reason, Detail;

            public MicFailure(AudioField field,string reason,string detail) {
                Field=field;
                Reason=reason;
                Detail=detail;
            }
        }

        readonly Button factory=new Button(), settings=new Button(), history=new Button();
        readonly Button runTest=new Button();
        readonly HashSet<int> completedTests=new HashSet<int>();
        readonly Queue<int> queuedTests=new Queue<int>();
        readonly string stationFile;
        readonly string recordDir;
        StationLimits limits;
        readonly RemoteKeyPanel remoteKeys=new RemoteKeyPanel();
        readonly Label remoteStatus=new Label();
        bool gattReady, factoryRunning, armed, needsReconnect, irSeen, keyTestReady;
        bool toneTest, toneCompleted, voiceStoppedEarly, voiceStopRequested, voiceStopSent;
        int irPhase, irSub;
        bool irDongleArmed, irTxAck, irDeviceReady, irEmitterDone, irEmitterPass;
        string irResult="", irTxError="", irEmitterDetail="", irSendSummary="", irCapWidths="";
        bool irBoardDone;
        int irBoardStatus, irBoardKind, irBoardPeriod;
        uint irBoardFrame;
        DateTime batteryStartedAt=DateTime.MinValue;
        int[] testOrder;
        readonly WaveformView waveView=new WaveformView();
        Control audioPanel;
        LiveWave liveWave;
        int step, keyCount;
        uint keyMask, requiredMask;
        int requiredKeys;
        byte due;
        string sim="",version="",chipid="",runId="";
        DateTime stepEnd, toneEnd;
        DateTimeOffset voiceRequestedAt;
        DateTimeOffset? voiceStartedAt;
        DateTime cancelledKeyStartEnd;
        DateTime nextArm;
        DateTime autoArmNext,autoArmDeadline;
        bool autoArmWaiting,autoArmBlocked,autoArmPaused;
        string armReason="";
        VoiceCapture capture;
        SoundPlayer player;
        MemoryStream tone;

        void InitFactory(FlowLayoutPanel top) {
            limits=StationLimits.Read(stationFile);
            AddButton(top,factory,"进入厂测",delegate {if(!factoryRunning)StartFactory();else FinishFactory();});
            AddButton(top,settings,"工位配置",delegate {EditStation();});
            AddButton(top,history,"历史记录",delegate {History();});
        }
        bool CanStartTest(int op) {
            return factoryRunning && (armed || op==RssiTest) && gattReady && handle>=0 && step==0 && due==0 && pending=="" &&
                !needsReconnect && cancelledKeyStartEnd==DateTime.MinValue && (op!=RssiTest || !rssiNeedsReconnect) &&
                testOrder!=null && Array.IndexOf(testOrder,op)>=0;
        }
        bool CanStartManualTest(int op) {
            return queuedTests.Count==0 && CanStartTest(op);
        }
        void StartManualTest(int op) {
            if(!CanStartManualTest(op))return;
            StartTest(op);
        }
        void StartTest(int op) {
            completedTests.Remove(op);
            EnterStep(op);
        }
        void StartQueuedTest() {
            if(queuedTests.Count==0 || pending!="")return;
            int op=queuedTests.Dequeue();
            if(CanStartTest(op)) {
                StartTest(op);
                return;
            }
            queuedTests.Clear();
            status.Text="无法开始 "+TestName(op)+"，已停止后续测试";
            UpdateControls();
        }
        void InitRemotePanel(Control panel) {
            remoteStatus.Dock=DockStyle.Top;remoteStatus.Height=30;remoteStatus.TextAlign=ContentAlignment.MiddleCenter;
            remoteKeys.Dock=DockStyle.Fill;
            panel.Controls.Add(remoteKeys);panel.Controls.Add(remoteStatus);remoteKeys.BringToFront();
            UpdateKeyDisplay();
        }
        void UpdateKeyDisplay(){remoteKeys.TestedMask=keyMask;remoteStatus.Text=String.Format("实体按键检测 {0}/{1}",keyCount,requiredKeys>0?requiredKeys:29);}
        void ClearCurrentTests() {
            factoryRunning=false;
            testOrder=null;
            completedTests.Clear();
            queuedTests.Clear();
            sim=version=chipid=runId="";
            keyMask=0;keyCount=0;requiredKeys=0;
            UpdateKeyDisplay();
            ResetAudio();
            foreach(int op in TestProjects) Set(op,"未测试","");
        }
        void StartFactory() {
            if(!gattReady || handle<0 || factoryRunning || autoArmWaiting || pending!="" || needsReconnect || editingTests ||
                cancelledKeyStartEnd!=DateTime.MinValue)return;
            int[] enabled=limits.Order();
            if(enabled.Length==0)return;
            if(!limits.Valid) {EditStation();return;}
            if(!limits.Confirmed) {
                using(var dialog=CreateDebugConfirmation())
                    if(ShowFactoryDialog(dialog)!=DialogResult.OK)return;
            }
            if(!armed && RequiresArm(enabled)) {
                using(var dialog=CreateArmConfirmation())
                    if(ShowFactoryDialog(dialog)!=DialogResult.OK)return;
            }
            BeginRun(enabled);
        }
        static bool RequiresArm(int[] enabled) {
            return Array.Exists(enabled,op=>op!=RssiTest);
        }
        DialogResult ShowFactoryDialog(Form dialog) {
            bool paused=autoArmPaused;
            autoArmPaused=true;
            try {return dialog.ShowDialog(this);}
            finally {autoArmPaused=paused;}
        }

        void ResetAutoArm() {
            cancelledKeyStartEnd=DateTime.MinValue;
            autoArmWaiting=autoArmBlocked=false;
            autoArmNext=DateTime.MinValue;
        }

        void PollAutoArm(DateTime now) {
            if(autoArmWaiting) {
                if(now>=autoArmDeadline) {
                    autoArmWaiting=false;
                    needsReconnect=true;
                    status.Text="遥控器未应答厂测握手，请重新连接";
                    UpdateControls();
                }
                return;
            }
            if(autoArmBlocked || autoArmPaused || armed || factoryRunning || editingTests ||
                !gattReady || !linkVerified || needsReconnect || handle<0 || pending!="" || now<autoArmNext)return;
            if(!limits.Valid)return;
            int[] enabled=limits.Order();
            if(!RequiresArm(enabled))return;

            autoArmWaiting=true;
            autoArmDeadline=now.AddSeconds(limits.TimeoutSeconds);
            status.Text="同时按住菜单键 K18 和左方向键 K8，自动进入厂测";
            SendFactory(1,true);
        }

        bool HandleAutoArmReply(byte[] packet) {
            if(!autoArmWaiting || packet.Length<4 || packet[0]!=0xF7 || packet[1]!=0x56 || packet[2]!=0x46)return false;
            if(packet.Length==4 && packet[3]==1) {
                autoArmWaiting=false;
                armed=true;
                BeginRun(limits.Order());
                status.Text="厂测模式已进入，请松开组合键；选择项目后手动开始"+(limits.Confirmed?"":"（本轮记录为 DEBUG）");
                WriteLog("< FT 1");
                return true;
            }
            if((packet.Length==5 || packet.Length==14) && packet[3]==255 && packet[4]==1) {
                // A new ARM probe is safe only after a genuine rejection of the previous one.
                autoArmWaiting=false;
                autoArmNext=DateTime.UtcNow.AddMilliseconds(1200);
                if(packet.Length==14 && (packet[5]&0xFC)!=0)
                    status.Text="暂不能进入厂测："+ArmFailure(packet);
                UpdateControls();
                return true;
            }
            return false;
        }
        void BeginRun(int[] enabled) {
            ClearCurrentTests();
            factoryRunning=true;
            testOrder=enabled;
            requiredMask=limits.KeyMask();
            for(int i=0;i<29;i++) if((requiredMask&(1u<<i))!=0) requiredKeys++;
            UpdateKeyDisplay();
            runId=DateTime.Now.ToString("yyyyMMdd_HHmmss_fff",CultureInfo.InvariantCulture)+"_"+target;
            if(!armed && RequiresArm(enabled)) EnterStep(1);
            else {
                status.Text="请选择检测项目并手动开始";
                UpdateControls();
            }
        }
        void EnterStep(int op,bool useTone=true) {
            step=op;status.Text="测试中："+TestName(op);due=(byte)op;stepEnd=DateTime.UtcNow.AddSeconds(limits.TimeoutSeconds);
            if(op!=1 && (op!=8 || useTone)) Set(op,"测试中","");
            switch(op) {
                case 1:armReason="";nextArm=DateTime.UtcNow;status.Text="请同时按住菜单+左方向，等待厂测模式确认…";break;
                case 2:version="";break;
                case 3:keyMask=0;keyCount=0;keyTestReady=false;UpdateKeyDisplay();Set(op,"测试中","请松开组合键，再逐个按键");stepEnd=DateTime.UtcNow.AddSeconds(limits.KeySeconds);break;
                case 4:Set(op,"测试中","等待 CAT1 电源域稳定");batteryStartedAt=DateTime.MinValue;break;
                case 6:Set(op,"测试中","探测 230400/115200/9600");break;
                case 7:Set(op,"测试中","读取本次 AT+ECICCID");sim="";break;
                case ChipIdTest:Set(op,"测试中","读取芯片 Flash UUID");chipid="";break;
                case 5:due=0;irSub=0;irSendSummary="";ResetIrSendSub();Set(op,"测试中","发送测试：等待红外小板采集就绪，采集 "+IrCodeLabel(limits.IrTxK1));break;
                case IrRecvTest:due=0;irSub=0;irPhase=1;ResetIrRecvSub();Set(op,"测试中","接收测试：等待遥控器红外接收启动");break;
                case 8:
                    ResetAudio();
                    toneTest=useTone;
                    if(!toneTest)status.Text="录音：等待遥控器 MIC 启动";
                    capture=new VoiceCapture();
                    voiceRequestedAt=DateTimeOffset.Now;
                    voiceStartedAt=null;
                    break;
                case RssiTest:due=0;BeginRssi();break;
            }
            UpdateControls();
        }
        // PollFactory starts the next selected test after the receive handlers return
        // and the outstanding UART command has been acknowledged.
        void CompleteStep(string message=null) {
            int finished=step;due=0;step=0;stepEnd=DateTime.MaxValue;
            if(finished==1) {
                status.Text="厂测模式已进入，请松开组合键；选择项目后手动开始";
            } else {
                bool projectTest=finished!=8 || toneTest;
                string name=projectTest?TestName(finished):"录音";
                bool incomplete=projectTest && rows[finished].SubItems[1].Text=="未完成";
                if(projectTest) {
                    if(!incomplete)completedTests.Add(finished);
                    ClearProjectSelection(rows[finished]);
                }
                status.Text=message??(name+" 已结束");
                if(incomplete && queuedTests.Count>0) {
                    queuedTests.Clear();
                    status.Text+="；已停止后续测试";
                } else if(queuedTests.Count>0) {
                    status.Text+="；下一项 "+TestName(queuedTests.Peek());
                } else if(message==null) {
                    status.Text+="；选择项目后手动开始，或结束厂测";
                }
            }
            UpdateControls();
        }

        void CancelKeyTest() {
            if(!factoryRunning || step!=3)return;
            // FT_KEYS can stay busy on the remote until the operator releases the keys.
            bool awaitingStart=due==0 && !keyTestReady;
            if(awaitingStart)cancelledKeyStartEnd=DateTime.UtcNow.AddSeconds(limits.TimeoutSeconds);
            keyTestReady=false;
            Set(3,"未完成","手动取消；"+KeyTestResult());
            CompleteStep(awaitingStart?"已取消按键测试，请松开按键":"已取消按键测试");
        }

        void ResolveCancelledKeyStart() {
            cancelledKeyStartEnd=DateTime.MinValue;
            if(factoryRunning)status.Text="已取消按键测试，可重新选择项目或结束厂测";
            UpdateControls();
        }

        void PollCancelledKeyStart(DateTime now) {
            if(cancelledKeyStartEnd==DateTime.MinValue || now<cancelledKeyStartEnd)return;
            cancelledKeyStartEnd=DateTime.MinValue;
            needsReconnect=true;
            status.Text="遥控器未确认按键启动，请重新连接后复测";
            UpdateControls();
        }
        static string IrCodeLabel(string code) {
            string proto=(code??"").Split(',')[0].ToUpperInvariant();
            if(proto=="RC6")return "RC6 36 kHz";
            if(proto=="NEC")return "NEC 38 kHz";
            return proto;
        }
        static double IrNominalHz(string protocol) {
            return String.Equals(protocol,"RC6",StringComparison.OrdinalIgnoreCase)?36000.0:38000.0;
        }
        void ResetIrSendSub() {
            irDongleArmed=irSeen=irTxAck=false;
            irResult=irTxError=irCapWidths="";
            irPhase=1;
        }
        void PollIrSend() {
            if(irPhase==1){irPhase=2;Send("AT+VCRCAP");}
            else if(irPhase==4){irPhase=5;SendFactory(irSub==0?(byte)5:(byte)11);}
        }
        void HandleIrSendEvent(string value) {
            if(irPhase!=5){WriteLog("忽略未就绪红外采集事件: "+value);return;}
            string label=IrCodeLabel(irSub==0?limits.IrTxK1:limits.IrTxK2);
            if(value=="TIMEOUT"){FailStep("未捕获到 "+label+" 信号");return;}
            if(value.StartsWith("INVALID")){
                string detail=value.Length>7?value.Substring(8):"";
                FailStep(label+" 信号解码失败"+
                    (detail==""?"":"（"+detail+"）")+(irCapWidths==""?"":" 诊断: "+irCapWidths));
                return;
            }
            irSeen=true;irResult=value;
            if(irTxAck || irTxError!="")FinishIrSendSub();
        }
        void IrSendAck(bool accepted,string failure) {
            if(irPhase!=5 || irTxAck || irTxError!="")return;
            if(!accepted){irTxError=failure;FailStep(failure);return;}
            irTxAck=true;
            if(irSeen)FinishIrSendSub();
        }
        void FinishIrSendSub() {
            string expected=irSub==0?limits.IrTxK1:limits.IrTxK2;
            string proto=expected.Split(',')[0].ToUpperInvariant();
            Match m=Regex.Match(irResult,@"^([A-Z0-9]+),([0-9A-F]{2}),([0-9A-F]{2}),(\d+)$");
            if(!m.Success){FailStep("发送 "+proto+" 回包格式错误: "+irResult);return;}
            string code=m.Groups[1].Value+","+m.Groups[2].Value+","+m.Groups[3].Value;
            if(code!=expected){FailStep("发送 "+m.Groups[1].Value+" 码不符: "+code+"，期望 "+expected);return;}
            // AT+VCRCAP reports the already rounded carrier frequency in Hz.
            double hz=Double.Parse(m.Groups[4].Value,CultureInfo.InvariantCulture);
            double nominal=IrNominalHz(m.Groups[1].Value);
            if(hz<nominal*0.85 || hz>nominal*1.15){FailStep("发送 "+proto+" 载波频率异常: "+hz.ToString("0",CultureInfo.InvariantCulture)+" Hz");return;}
            string measured=code+" @ "+hz.ToString("0",CultureInfo.InvariantCulture)+" Hz";
            if(irSub==0){
                irSendSummary=measured;irSub=1;ResetIrSendSub();
                Set(5,"测试中","发送 "+code+" 正常，继续等待小板采集 "+IrCodeLabel(limits.IrTxK2));
            }
            else{Set(5,"PASS",irSendSummary+"；"+measured+" 通过");CompleteStep();}
        }
        void ResetIrRecvSub() {
            irDeviceReady=irBoardDone=irEmitterDone=irEmitterPass=false;
            irBoardStatus=irBoardKind=irBoardPeriod=0;irBoardFrame=0;
            irEmitterDetail="";
            irPhase=1;
        }
        void PollIrRecv() {
            if(irPhase==1){irPhase=2;SendFactory((byte)IrRecvTest);}
            else if(irPhase==3){irPhase=4;Send("AT+VCRTX="+(irSub==0?limits.IrK1:limits.IrK2));}
        }
        void HandleIrTxEvent(string value) {
            if(irPhase!=4){WriteLog("忽略未就绪红外发射事件: "+value);return;}
            irEmitterDone=true;
            Match m=Regex.Match(value,@"^(NEC|RC6),([0-9A-Fa-f]{2}),([0-9A-Fa-f]{2}),(PASS|FAIL|ABORT),(\d+)/(\d+),(\d+)/(\d+)$");
            if(!m.Success){irEmitterPass=false;irEmitterDetail="格式错误 "+value;TryFinishIrRecvSub();return;}
            string expected=irSub==0?limits.IrK1:limits.IrK2;
            string code=m.Groups[1].Value.ToUpperInvariant()+","+m.Groups[2].Value.ToUpperInvariant()+","+m.Groups[3].Value.ToUpperInvariant();
            int marksLow=Int32.Parse(m.Groups[5].Value),marksTotal=Int32.Parse(m.Groups[6].Value);
            int spacesHigh=Int32.Parse(m.Groups[7].Value),spacesTotal=Int32.Parse(m.Groups[8].Value);
            irEmitterPass=m.Groups[4].Value=="PASS" && code==expected &&
                marksTotal>0 && marksLow==marksTotal && spacesTotal>0 && spacesHigh==spacesTotal;
            irEmitterDetail=value;
            TryFinishIrRecvSub();
        }
        void TryFinishIrRecvSub() {
            if(step!=IrRecvTest || !irEmitterDone || !irBoardDone)return;
            string expected=irSub==0?limits.IrK1:limits.IrK2;
            string label=IrCodeLabel(expected);
            string[] parts=expected.Split(',');
            string proto=parts[0].ToUpperInvariant();
            if(!irEmitterPass){FailStep("红外小板发射 "+label+" 失败: "+irEmitterDetail);return;}
            if(irBoardStatus!=1){FailStep("遥控器未接收到 "+label+" 信号");return;}
            int expectedKind=proto=="RC6"?1:2;
            if(irBoardKind!=expectedKind){FailStep("遥控器接收协议不符: kind="+irBoardKind);return;}
            uint expectedFrame;
            if(proto=="NEC"){
                uint a=Convert.ToUInt32(parts[1],16),c=Convert.ToUInt32(parts[2],16);
                expectedFrame=a|((~a&0xFFu)<<8)|(c<<16)|((~c&0xFFu)<<24);
            }else{
                uint sys=Convert.ToUInt32(parts[1],16),cmd=Convert.ToUInt32(parts[2],16);
                expectedFrame=0x80100000u|((sys&0x7Fu)<<8)|cmd;
            }
            if(irBoardFrame!=expectedFrame){FailStep("接收 "+proto+" 码不符: "+irBoardFrame.ToString("X8")+"，期望 "+expectedFrame.ToString("X8"));return;}
            double hz=irBoardPeriod>0?64000000.0/irBoardPeriod:0;
            double nominal=IrNominalHz(proto);
            if(hz<nominal*0.85 || hz>nominal*1.15){FailStep("接收 "+proto+" 载波频率异常: "+hz.ToString("0",CultureInfo.InvariantCulture)+" Hz");return;}
            if(irSub==0){irSub=1;ResetIrRecvSub();Set(IrRecvTest,"测试中","接收 "+label+" 正常，继续等待 "+IrCodeLabel(limits.IrK2));}
            else{Set(IrRecvTest,"PASS","接收 "+IrCodeLabel(limits.IrK1)+" + "+IrCodeLabel(limits.IrK2)+" 通过");CompleteStep();}
        }
        void FailStep(string reason) {
            if(step==8) {
                CompleteVoice(reason);
                return;
            }
            Set(step,"FAIL",reason);
            CompleteStep();
        }
        void SendFactory(byte op,bool quiet=false) {
            if(pending!="" || port==null || handle<0)return;
            byte[] head=Encoding.ASCII.GetBytes("AT+SEND="+handle.ToString("D4")+",4,");
            var data=new byte[head.Length+5];Buffer.BlockCopy(head,0,data,0,head.Length);
            data[head.Length]=0xF7;data[head.Length+1]=0x56;data[head.Length+2]=0x46;data[head.Length+3]=op;data[head.Length+4]=13;
            try {pending="FACTORY:"+op;deadline=DateTime.UtcNow.AddSeconds(3);port.Write(data,0,data.Length);if(!quiet)WriteLog("> "+pending);}
            catch(Exception ex){WriteLog(ex.Message);AbortFactory("串口写入失败");ClosePort();}
        }
        void PollFactory() {
            if(!factoryRunning)return;
            if(handle<0 || !gattReady){AbortFactory("链路断开");return;}
            if(step==0) {
                StartQueuedTest();
                return;
            }
            DateTime now=DateTime.UtcNow;
            if(step==RssiTest) {PollRssi(now);return;}
            if(step==8) {
                if(liveWave!=null)waveView.SetLiveSamples(liveWave.Snapshot());
                if(capture!=null && capture.Started)waveView.SetLiveElapsed(capture.RecordedSamples);
                ShowAudioMetrics(capture,null);
                if(!voiceStopRequested && !voiceStopSent && now>=toneEnd) {
                    toneCompleted=toneTest;
                    RequestVoiceStop();
                }
                if(voiceStopRequested && !voiceStopSent && due==0 && pending=="") {
                    voiceStopSent=true;
                    SendFactory(9);
                    UpdateControls();
                    return;
                }
            }
            if(now>stepEnd) {
                if(step==1){AbortFactory("厂测进入超时；"+(armReason==""?"无遥控器应答":armReason));return;}
                if(step==8){
                    if(!voiceStopSent && pending=="") SendFactory(9);
                    CompleteVoice(capture!=null && capture.Started?"等待录音结束超时":"语音启动超时");
                    AbortFactory("语音事务未确认结束，请重新连接");
                    return;
                }
                if(step==3){
                    Set(3,"FAIL",KeyTestResult());
                    if(keyTestReady && pending==""){CompleteStep();return;}
                } else Set(step,"未完成","未收到实测结果或超时");
                AbortFactory("项目超时，请重新连接后复测");
                return;
            }
            if(pending!="")return;
            if(step==1 && now<nextArm)return;
            if(step==5){PollIrSend();return;}
            if(step==IrRecvTest){PollIrRecv();return;}
            if(due!=0){byte op=due;due=0;SendFactory(op);if(op==4)batteryStartedAt=DateTime.UtcNow;}
        }
        void FactoryAck(string cmd,bool ok,string reply=null) {
            if(autoArmWaiting && cmd=="FACTORY:1" && !ok) {
                autoArmWaiting=false;
                autoArmBlocked=true;
                status.Text="Dongle 拒绝自动厂测握手，可尝试手动进入厂测";
            }
            if(!ok && cmd=="FACTORY:3" && step!=3 && rows[3].SubItems[1].Text=="未完成") {
                ResolveCancelledKeyStart();
                return;
            }
            if(!factoryRunning)return;
            if(cmd.StartsWith("FACTORY:") && !ok) {
                AbortFactory("Dongle 拒绝发送厂测命令");
                return;
            }
            if(step==0)return;
            if(step==RssiTest && cmd.StartsWith("AT+GRSSI=")){AckRssi(ok);return;}
            if(cmd=="AT+VCRCAP") {
                if(ok && irPhase==2){irDongleArmed=true;irPhase=3;}
                else if(!ok)FailStep("Dongle 红外小板接收采集初始化失败"+(String.IsNullOrEmpty(reply)?"":"（"+reply+"）"));
            } else if(cmd=="AT+VCRTX" || cmd.StartsWith("AT+VCRTX=")) {
                if(!ok){
                    string detail="Dongle 拒绝驱动红外小板"+(String.IsNullOrEmpty(reply)?"":"（"+reply+"）");
                    WriteLog(detail);
                    irEmitterDone=true;irEmitterPass=false;irEmitterDetail=detail;
                    TryFinishIrRecvSub();
                }
            }
        }
        void FactoryLine(string line) {
            int h;
            if(line.StartsWith("+VCRGATT:") && Int32.TryParse(line.Substring(9),out h) && h==handle && linkVerified) {
                gattReady=true;status.Text="GATT 服务已订阅 / "+target+"，允许开启厂测";
            }
            if(linkVerified && line.StartsWith("+VCRPAIR:")) {
                Match pair=Regex.Match(line,@"^\+VCRPAIR:(\d{1,4}),(OK|FAIL)$");
                if(pair.Success && Int32.Parse(pair.Groups[1].Value,CultureInfo.InvariantCulture)==handle)
                    paired=pair.Groups[2].Value=="OK";
            }
            if(step==RssiTest && line.StartsWith("+GRSSI:")) ReadRssi(line);
            if(factoryRunning && step==5 && line.StartsWith("+VCRCAP:")){
                string value=line.Substring(8);
                if(value.StartsWith("W,") || value.StartsWith("DBG,")){
                    if(irPhase==5)irCapWidths=value.Substring(value.IndexOf(',')+1);
                    return;
                }
                if(value=="READY"){
                    if(irPhase==3){irDongleArmed=true;irPhase=4;Set(5,"测试中","红外小板接收采集已就绪，等待遥控器发 "+(irSub==0?limits.IrTxK1:limits.IrTxK2));}
                    else WriteLog("忽略未就绪红外采集 READY");
                } else HandleIrSendEvent(value);
                return;
            }
            if(factoryRunning && step==IrRecvTest && line.StartsWith("+VCRTX:")){HandleIrTxEvent(line.Substring(7));return;}
        }
        internal static string ArmFailure(byte[] p) {
            if(p.Length!=14)return "实体组合键未确认，或设备忙（旧固件未报告具体原因）";
            string[] reasons={"未识别菜单K18","未识别左方向K8","OTA会话忙","OTA下载忙","UPG会话忙","UPG已订阅","红外忙","语音采集中"};
            var blocked=new List<string>();for(int i=0;i<8;i++)if((p[5]&(1<<i))!=0)blocked.Add(reasons[i]);
            return String.Join("、",blocked.ToArray())+String.Format("；KEYDATA0/1={0:X8}/{1:X8}",BitConverter.ToUInt32(p,6),BitConverter.ToUInt32(p,10));
        }
        void OnPacket(int h,byte[] p) {
            if(h!=handle || HandleAutoArmReply(p))return;
            if(p.Length>=4 && p[0]==0xF7 && p[1]==0x56 && p[2]==0x46) {
                int op=p[3],n=p.Length-4;
                if(cancelledKeyStartEnd!=DateTime.MinValue && ((op==3 && n==0) || (op==255 && n==1 && p[4]==3))) {
                    ResolveCancelledKeyStart();
                    return;
                }
                if(!factoryRunning || step==0)return;
                if(op==255 && (n==1 || (n==10 && p[4]==1))) {
                    if(step==8 && p[4]==9 && voiceStopSent) {
                        CompleteVoice("遥控器拒绝停止录音");
                        AbortFactory("语音事务未确认结束，请重新连接");
                        return;
                    }
                    if(step!=p[4])return;
                    if(step==1){
                        armReason=ArmFailure(p);WriteLog("ARM拒绝: "+armReason);
                        status.Text="请保持菜单+左方向："+armReason;
                        // Retry only after a real DUT rejection, never on missing responses.
                        nextArm=DateTime.UtcNow.AddMilliseconds(1200);due=1;return;
                    }
                    FailStep("遥控器返回错误 "+p[4]);
                    return;
                }
                if(op==0x83 && step==3 && keyTestReady && n==1 && p[4]>=1 && p[4]<=29) {
                    uint bit=1u<<(p[4]-1);
                    if((requiredMask&bit)!=0 && (keyMask&bit)==0){keyMask|=bit;keyCount++;UpdateKeyDisplay();}
                    Set(3,keyCount==requiredKeys?"PASS":"测试中",KeyTestResult());
                    if(keyCount==requiredKeys)CompleteStep();return;
                }
                bool irSendReply=step==5 && (op==5 || op==11);
                if(op!=step && !irSendReply)return;
                WriteLog("< FT "+op+(n>0?" "+BitConverter.ToString(p,4,n):""));
                switch(op) {
                    case 1: if(n==0){armed=true;CompleteStep();} break;
                    case 2:
                        string reportedVersion=Encoding.ASCII.GetString(p,4,n);
                        if(!Regex.IsMatch(reportedVersion,@"\A[0-9]{8}\z")) {
                            FailStep("固件版本回包应为 8 位数字");
                            break;
                        }
                        version=reportedVersion;
                        Set(2,VersionReadState,version);
                        CompleteStep();
                        break;
                    case 3: if(n==0){keyTestReady=true;status.Text="请逐个按下 "+requiredKeys+" 个实体按键";}break;
                    case 4: if(n==2){
                        if(batteryStartedAt!=DateTime.MinValue){
                            long batteryElapsedMs=(long)Math.Round((DateTime.UtcNow-batteryStartedAt).TotalMilliseconds);
                            WriteLog("电池取样耗时: "+batteryElapsedMs.ToString(CultureInfo.InvariantCulture)+" ms（下发 FT4 至收到电压）");
                            batteryStartedAt=DateTime.MinValue;
                        }
                        int mv=p[4]|p[5]<<8;Set(4,!limits.Confirmed?"已测":mv>=limits.BatMin && mv<=limits.BatMax?"PASS":"FAIL",mv+" mV");CompleteStep();
                    }break;
                    case 6: if(n==1 && p[4]<3){Set(6,"PASS","AT OK @ "+new[]{230400,115200,9600}[p[4]]+" baud");CompleteStep();}break;
                    case 7: if(n>=8 && n<=10){sim+=Encoding.ASCII.GetString(p,4,n);if(sim.Length>=18){
                        bool ok=Regex.IsMatch(sim,@"^[0-9a-fA-F]{18,20}$");Set(7,ok?"PASS":"FAIL",sim);CompleteStep();}}break;
                    case ChipIdTest: {
                        if(n!=16) {FailStep("芯片 ChipID 回包应为 16 字节");break;}
                        chipid=BitConverter.ToString(p,4,16).Replace("-","");
                        bool programmed=false;
                        for(int i=4;i<20;i++) if(p[i]!=0x00 && p[i]!=0xFF) {programmed=true;break;}
                        if(!programmed) WriteLog("芯片 ChipID 为全 00 或全 FF，UUID 未写入");
                        Set(ChipIdTest,programmed?"PASS":"FAIL",chipid);
                        CompleteStep();
                        break;
                    }
                    case IrRecvTest:
                        if(n==1 && p[4]==1) {
                            irDeviceReady=true;irPhase=3;
                            Set(IrRecvTest,"测试中","遥控器接收已就绪，等待小板发射 "+IrCodeLabel(irSub==0?limits.IrK1:limits.IrK2));
                        } else if(n==1) {
                            FailStep("遥控器红外接收启动失败");
                        } else if(n==8) {
                            if(!irDeviceReady) {
                                string[] reasons={"未知原因","采集已在运行","目标键不可学习","OTA 会话占用","红外发射尚未结束","CAT1 忙","C 堆分配采集缓冲失败"};
                                int code=p[5],block=p[6]|p[7]<<8;
                                string why=code>=1 && code<reasons.Length?reasons[code]:"原因码 "+code;
                                FailStep("遥控器红外接收启动失败："+why+(code==6?"（最大可分配 "+block+" 字节）":""));
                                break;
                            }
                            irBoardDone=true;irBoardStatus=p[4];irBoardKind=p[5];
                            irBoardFrame=BitConverter.ToUInt32(p,6);
                            irBoardPeriod=p[10]|p[11]<<8;
                            TryFinishIrRecvSub();
                        } else FailStep("遥控器红外接收回包长度错误");
                        break;
                    case 11:
                    case 5:
                        if(step==5) {
                            int expectedOp=irSub==0?5:11;
                            if(op!=expectedOp){FailStep("遥控器发码应答与当前子项不符");break;}
                            if(n!=1){FailStep("遥控器发码回包长度错误");break;}
                            IrSendAck(p[4]==1,"遥控器拒绝发码");
                        }
                        break;
                }
            } else if(factoryRunning && step==8 && capture!=null) {
                int previousBytes=capture.AcceptedBytes;
                bool was=capture.Started;
                capture.Feed(p);
                if(!was && capture.Started) {
                    voiceStartedAt=DateTimeOffset.Now;
                    try {liveWave=new LiveWave(limits.SbcDecoder);}
                    catch(Exception ex){WriteLog("实时 PCM 解码不可用："+ex.Message);}
                    if(!voiceStopRequested && toneTest) {
                        try {
                            tone=AudioMetrics.Tone();
                            player=new SoundPlayer(tone);
                            player.Play();
                            toneEnd=DateTime.UtcNow.AddSeconds(AudioMetrics.ToneSeconds);
                        } catch(Exception ex) {
                            WriteLog("电脑扬声器播放失败："+ex.Message);
                            voiceStoppedEarly=true;
                            RequestVoiceStop();
                        }
                    } else if(!voiceStopRequested) toneEnd=DateTime.UtcNow.AddSeconds(limits.RecordingSeconds);
                    status.Text=toneTest?"正在采集 1 kHz 测试音":"正在录音";
                    stepEnd=toneEnd==DateTime.MaxValue?stepEnd:toneEnd.AddSeconds(10);
                }
                capture.FeedWave(liveWave,previousBytes);
                if(capture.Ended) {
                    if(toneTest && DateTime.UtcNow>=toneEnd)toneCompleted=true;
                    CompleteVoice();
                }
            }
        }
        string KeyTestResult() {
            string progress=keyCount+"/"+requiredKeys;
            if(keyCount==requiredKeys)return progress;
            var missing=new List<string>();
            for(int i=0;i<29;i++)
                if((requiredMask&(1u<<i))!=0 && (keyMask&(1u<<i))==0)missing.Add("K"+(i+1));
            return progress+"；缺失 "+String.Join(" ",missing);
        }
        // No hardware or serial writes: exercise the real connection/ARM handlers.
        internal bool TestScanConnectionAndAutoArm() {
            if(devices.Handle==IntPtr.Zero)return false;
            ready=true;
            pending="AT+SCAN=1";
            OnLine("OK");
            if(limits.ScanSeconds!=30)return false;
            PollScan(TimeSpan.FromSeconds(20));
            if(status.Text!="正在扫描 20/30 秒")return false;
            limits.ScanSeconds=7;
            PollScan(TimeSpan.FromSeconds(5));
            if(status.Text!="正在扫描 5/7 秒")return false;
            limits.ScanSeconds=30;
            OnLine("+ADVINFO:112233AABBCC,0,-54,0201060C09476568756152656D6F7465");
            if(devices.Items.Count!=1 || link.Enabled)return false;
            devices.Items[0].Selected=true;
            if(!link.Enabled || !scanning)return false;
            ToggleLink();
            if(!connecting || !scanning || target!="112233AABBCC")return false;
            pending="AT+SCAN=0";
            OnLine("OK");
            if(scanning || !connecting || !status.Text.StartsWith("正在设置蓝牙连接间隔",StringComparison.Ordinal))return false;
            pending=ConfigureConnectionInterval;
            OnLine("OK");
            if(scanning || !connecting || !status.Text.StartsWith("正在连接 ",StringComparison.Ordinal))return false;
            OnLine("+VCRLINK:0,112233AABBCC,0");
            DateTime now=DateTime.UtcNow;
            PollAutoArm(now);
            if(autoArmWaiting || connectionStatus.Text!="连接中")return false;
            OnLine("+VCRGATT:0");
            OnLine("+VCRPAIR:1,OK");
            if(connectionStatus.Text!="已连接")return false;
            OnLine("+VCRPAIR:0,OK");
            if(connectionStatus.Text!="已配对" || connectionStatus.Tint!=ProjectStatusColor("PASS"))return false;
            PollAutoArm(now);
            if(!autoArmWaiting || factoryRunning || runId!="")return false;
            var accepted=new byte[]{0xF7,0x56,0x46,1};
            OnPacket(1,accepted);
            if(!autoArmWaiting || factoryRunning)return false;
            OnPacket(0,new byte[]{0xF7,0x56,0x46,255,1});
            PollAutoArm(autoArmNext.AddMilliseconds(-1));
            if(autoArmWaiting || factoryRunning)return false;
            PollAutoArm(autoArmNext);
            OnPacket(0,accepted);
            if(!armed || !factoryRunning || autoArmWaiting || runId=="" || step!=0 || due!=0 || queuedTests.Count!=0)return false;
            factoryRunning=false;
            OnLine("+VCRDOWN:0");
            return connectionStatus.Text=="未连接" && !paired && !autoArmWaiting;
        }

        internal bool TestFactoryWithoutSmp() {
            target="112233AABBCC";targetType=0;connecting=true;
            OnLine("+VCRLINK:0,112233AABBCC,0");
            if(gattReady)return false;
            OnLine("+VCRGATT:0");
            if(!gattReady || results.Items.Count!=limits.Order().Length)return false;
            testOrder=new[]{2,3,4,6,7,ChipIdTest,5,IrRecvTest,8};completedTests.Clear();factoryRunning=true;EnterStep(1);
            OnPacket(0,new byte[]{0xF7,0x56,0x46,1});
            // Old Dongle diagnostic events are not test results or workflow dependencies.
            OnLine("+VCRPAIRERR:0,SMP,08");OnLine("+VCRPAIR:0,FAIL");
            if(!armed || !factoryRunning || step!=0 || due!=0 || completedTests.Count!=0)return false;
            // Idle polling must not schedule version; a manual choice may start
            // any enabled project, including one that is not first in the list.
            PollFactory();if(step!=0 || due!=0)return false;
            limits.Confirmed=true;
            StartManualTest(4);if(step!=4 || due!=4)return false;
            batteryStartedAt=DateTime.UtcNow;
            OnPacket(0,new byte[]{0xF7,0x56,0x46,4,0x8A,0x0F});
            if(step!=0 || due!=0 || !completedTests.Contains(4) || !log.Text.Contains("电池取样耗时:"))return false;
            StartManualTest(2);if(step!=2 || due!=2)return false;
            // A real failure must wait for a manual retry instead of advancing.
            OnPacket(0,new byte[]{0xF7,0x56,0x46,255,2});
            if(step!=0 || due!=0 || rows[2].SubItems[1].Text!="FAIL")return false;
            StartManualTest(2);
            OnPacket(0,new byte[]{0xF7,0x56,0x46,2,48,51,48,56,48,48,48,48});
            if(step!=0 || due!=0 || !completedTests.Contains(2) ||
                rows[2].SubItems[1].Text!=VersionReadState || rows[2].SubItems[2].Text!="03080000")return false;
            int[] enabled=testOrder;
            testOrder=new[]{2,4};
            if(OverallResult()!="PASS")return false;
            foreach(var record in RunRows()) if(record[6]!="03080000")return false;
            testOrder=enabled;
            requiredMask=0x1fffffffu;requiredKeys=29;StartManualTest(3);
            OnPacket(0,new byte[]{0xF7,0x56,0x46,3});
            var keyEvent=new byte[]{0xF7,0x56,0x46,0x83,1};
            OnPacket(0,keyEvent);OnPacket(0,keyEvent);
            if(step!=3 || keyCount!=1 || completedTests.Contains(3))return false;
            if(!rows[3].SubItems[2].Text.StartsWith("1/29；缺失 ",StringComparison.Ordinal))return false;
            while(keyEvent[4]<requiredKeys){keyEvent[4]++;OnPacket(0,keyEvent);}
            if(step!=0 || due!=0 || !completedTests.Contains(3) || rows[3].SubItems[1].Text!="PASS" || remoteKeys.TestedMask!=requiredMask)return false;
            if(rows[3].SubItems[2].Text!="29/29")return false;
            StartManualTest(6);OnPacket(0,new byte[]{0xF7,0x56,0x46,6,0});
            if(step!=0 || due!=0 || !completedTests.Contains(6))return false;
            StartManualTest(7);foreach(string fragment in new[]{"1234567890","1234567890"}){var data=new List<byte>(new byte[]{0xF7,0x56,0x46,7});data.AddRange(Encoding.ASCII.GetBytes(fragment));OnPacket(0,data.ToArray());}
            if(step!=0 || due!=0 || sim.Length!=20 || !completedTests.Contains(7))return false;
            StartManualTest(ChipIdTest);
            if(step!=ChipIdTest || due!=ChipIdTest)return false;
            var blankId=new List<byte>(new byte[]{0xF7,0x56,0x46,ChipIdTest});blankId.AddRange(new byte[16]);
            OnPacket(0,blankId.ToArray());
            if(step!=0 || due!=0 || rows[ChipIdTest].SubItems[1].Text!="FAIL")return false;
            StartManualTest(ChipIdTest);
            var chipReply=new List<byte>(new byte[]{0xF7,0x56,0x46,ChipIdTest});
            chipReply.AddRange(new byte[]{0x00,0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xAA,0xBB,0xCC,0xDD,0xEE,0xFF});
            OnPacket(0,chipReply.ToArray());
            if(step!=0 || due!=0 || chipid!="00112233445566778899AABBCCDDEEFF" ||
                rows[ChipIdTest].SubItems[1].Text!="PASS" || !completedTests.Contains(ChipIdTest))return false;
            StartManualTest(ChipIdTest);
            OnPacket(0,new byte[]{0xF7,0x56,0x46,ChipIdTest,1,2,3});
            if(step!=0 || due!=0 || rows[ChipIdTest].SubItems[1].Text!="FAIL")return false;
            StartManualTest(8);OnPacket(0,new byte[]{0xF7,0x56,0x46,255,8});
            bool ok=step==0 && due==0 && !completedTests.Contains(8) && IsPartialRun();
            factoryRunning=false;handle=-1;return ok;
        }
        internal bool TestIrBridgeHandshake() {
            handle=0;gattReady=true;armed=true;factoryRunning=true;testOrder=new[]{5,IrRecvTest};completedTests.Clear();
            limits.IrK1="NEC,51,DC";limits.IrK2="RC6,26,0C";
            limits.IrTxK1="NEC,51,DC";limits.IrTxK2="NEC,3A,DC";
            var irDefaults=StationLimits.Parse(new[]{"Confirmed=1"});
            if(irDefaults.IrTxK1!="NEC,51,DC" || irDefaults.IrTxK2!="NEC,3A,DC" ||
                irDefaults.IrK1!="NEC,51,DC" || irDefaults.IrK2!="RC6,26,0C")return false;
            var irCustom=StationLimits.Parse(new[]{"IrTxK2=NEC,3C,DC"});
            if(!irCustom.Valid || StationLimits.Parse(irCustom.Lines()).IrTxK2!="NEC,3C,DC")return false;
            // Send test: one host item arms the small board's PB10 raw capture for each DUT transmission.
            StartManualTest(5);
            if(step!=5 || due!=0 || irPhase!=1)return false;
            irPhase=2;FactoryAck("AT+VCRCAP",true);
            if(!irDongleArmed || irPhase!=3)return false;
            FactoryLine("+VCRCAP:READY");
            if(irPhase!=4)return false;
            irPhase=5; // Simulates PollIrSend() sending FT_IR after the capture READY event.
            OnPacket(0,new byte[]{0xF7,0x56,0x46,5,1});
            FactoryLine("+VCRCAP:NEC,51,DC,38209");
            if(step!=5 || irSub!=1 || irPhase!=1 || rows[5].SubItems[1].Text!="测试中" ||
                !irSendSummary.Contains("NEC,51,DC @ 38209 Hz"))return false;
            irPhase=2;FactoryAck("AT+VCRCAP",true);
            if(irPhase!=3)return false;
            FactoryLine("+VCRCAP:READY");
            irPhase=5;
            OnPacket(0,new byte[]{0xF7,0x56,0x46,11,1});
            FactoryLine("+VCRCAP:NEC,3A,DC,38222");
            if(rows[5].SubItems[1].Text!="PASS" || step!=0 || !completedTests.Contains(5) ||
                !rows[5].SubItems[2].Text.Contains("NEC,51,DC @ 38209 Hz；NEC,3A,DC @ 38222 Hz 通过"))return false;
            // The previous firmware's RC6 STB power code must not pass the updated expected K2 code.
            StartManualTest(5);
            irPhase=2;FactoryAck("AT+VCRCAP",true);FactoryLine("+VCRCAP:READY");irPhase=5;
            OnPacket(0,new byte[]{0xF7,0x56,0x46,5,1});
            FactoryLine("+VCRCAP:NEC,51,DC,38209");
            irPhase=2;FactoryAck("AT+VCRCAP",true);FactoryLine("+VCRCAP:READY");irPhase=5;
            OnPacket(0,new byte[]{0xF7,0x56,0x46,11,1});
            FactoryLine("+VCRCAP:RC6,26,0C,36220");
            if(step!=0 || rows[5].SubItems[1].Text!="FAIL" ||
                !rows[5].SubItems[2].Text.Contains("期望 NEC,3A,DC"))return false;
            // Wrong carrier frequency or no capture fails the send item.
            StartManualTest(5);
            irPhase=2;FactoryAck("AT+VCRCAP",true);FactoryLine("+VCRCAP:READY");irPhase=5;
            OnPacket(0,new byte[]{0xF7,0x56,0x46,5,1});
            FactoryLine("+VCRCAP:NEC,51,DC,24000");
            if(step!=0 || rows[5].SubItems[1].Text!="FAIL" || !rows[5].SubItems[2].Text.Contains("24000 Hz"))return false;
            StartManualTest(5);
            irPhase=2;FactoryAck("AT+VCRCAP",true);FactoryLine("+VCRCAP:READY");irPhase=5;
            OnPacket(0,new byte[]{0xF7,0x56,0x46,5,1});
            FactoryLine("+VCRCAP:TIMEOUT");
            if(step!=0 || rows[5].SubItems[1].Text!="FAIL")return false;
            StartManualTest(5);
            irPhase=2;FactoryAck("AT+VCRCAP",true);FactoryLine("+VCRCAP:READY");irPhase=5;
            OnPacket(0,new byte[]{0xF7,0x56,0x46,5,1});
            FactoryLine("+VCRCAP:W,8976,4524,534,1716");
            FactoryLine("+VCRCAP:INVALID,FRAME,n=67,p=1684,pk=26,a=100,t=100");
            if(step!=0 || rows[5].SubItems[1].Text!="FAIL" || !rows[5].SubItems[2].Text.Contains("FRAME") || !rows[5].SubItems[2].Text.Contains("8976"))return false;
            // Receive test: DUT arms capture, Dongle emits NEC then RC6, both sides must agree.
            StartManualTest(IrRecvTest);
            if(step!=IrRecvTest || irPhase!=1 || irSub!=0)return false;
            OnPacket(0,new byte[]{0xF7,0x56,0x46,IrRecvTest,1});
            if(!irDeviceReady || irPhase!=3)return false;
            irPhase=4;
            FactoryLine("+VCRTX:NEC,51,DC,PASS,34/34,33/33");
            var necReply=IrReply(1,2,0x23DCAE51u,1664);
            OnPacket(0,necReply);
            if(step!=IrRecvTest || irSub!=1 || irPhase!=1 || rows[IrRecvTest].SubItems[1].Text!="测试中")return false;
            OnPacket(0,new byte[]{0xF7,0x56,0x46,IrRecvTest,1});
            irPhase=4;
            FactoryLine("+VCRTX:RC6,26,0C,PASS,33/33,33/33");
            OnPacket(0,IrReply(1,1,0x8010260Cu,1792));
            if(step!=0 || !completedTests.Contains(IrRecvTest) || rows[IrRecvTest].SubItems[1].Text!="PASS")return false;
            // A failed LED-current feedback or missing DUT capture fails the item.
            StartManualTest(IrRecvTest);
            OnPacket(0,new byte[]{0xF7,0x56,0x46,IrRecvTest,1});irPhase=4;
            FactoryLine("+VCRTX:NEC,51,DC,FAIL,0/34,33/33");
            OnPacket(0,IrReply(1,2,0x23DCAE51u,1664));
            if(step!=0 || rows[IrRecvTest].SubItems[1].Text!="FAIL")return false;
            // A rejected emitter command must wait for the DUT's final timeout result, not leave its capture running.
            StartManualTest(IrRecvTest);
            OnPacket(0,new byte[]{0xF7,0x56,0x46,IrRecvTest,1});irPhase=4;
            FactoryAck("AT+VCRTX=NEC,51,DC",false);
            if(step!=IrRecvTest)return false;
            OnPacket(0,IrReply(0,0,0u,0));
            if(step!=0 || rows[IrRecvTest].SubItems[1].Text!="FAIL")return false;
            // An APP1 capture-start failure is reported immediately with its reason, not as a 30s timeout.
            StartManualTest(IrRecvTest);
            OnPacket(0,new byte[]{0xF7,0x56,0x46,IrRecvTest,0,6,0x00,0x02,0,0,0,0});
            if(step!=0 || rows[IrRecvTest].SubItems[1].Text!="FAIL" ||
                !rows[IrRecvTest].SubItems[2].Text.Contains("启动失败") ||
                !rows[IrRecvTest].SubItems[2].Text.Contains("C 堆") ||
                !rows[IrRecvTest].SubItems[2].Text.Contains("512"))return false;
            StartManualTest(5);
            if(step!=5)return false;
            irPhase=2;FactoryAck("AT+VCRCAP",false,"ERROR:3");
            bool ok=step==0 && rows[5].SubItems[1].Text=="FAIL" && rows[5].SubItems[2].Text.Contains("ERROR:3");
            factoryRunning=false;handle=-1;return ok;
        }
        static byte[] IrReply(int status,int kind,uint frame,int period) {
            var p=new byte[]{0xF7,0x56,0x46,IrRecvTest,(byte)status,(byte)kind,0,0,0,0,0,0};
            p[6]=(byte)frame;p[7]=(byte)(frame>>8);p[8]=(byte)(frame>>16);p[9]=(byte)(frame>>24);
            p[10]=(byte)period;p[11]=(byte)(period>>8);return p;
        }
        void StopTone(){if(player!=null){player.Stop();player.Dispose();player=null;}if(tone!=null){tone.Dispose();tone=null;}}
        void CloseLiveWave(){if(liveWave!=null){try{liveWave.Dispose();}catch(Exception ex){WriteLog(ex.Message);}liveWave=null;}}
        void ResetAudio() {
            StopTone();StopReplay();CloseLiveWave();
            capture=null;
            waveView.SetRecording(null);
            toneEnd=DateTime.MaxValue;
            toneTest=toneCompleted=voiceStoppedEarly=voiceStopRequested=voiceStopSent=false;
            ShowAudioMetrics(null,null);
        }
        void RequestVoiceStop(){
            StopTone();
            voiceStopRequested=true;
            toneEnd=DateTime.MaxValue;
            stepEnd=DateTime.UtcNow.AddSeconds(10);
        }

        internal bool TestRecordingDuration() {
            limits=StationLimits.Parse(new[]{"TimeoutSeconds=20","RssiAverageMin=-65","Confirmed=1"});
            if(limits.RecordingSeconds!=120 || limits.TimeoutSeconds!=20 || limits.ScanSeconds!=30 || !limits.Confirmed ||
                !limits.Valid || StationLimits.Parse(new[]{"RecordingSeconds=121"}).Valid ||
                StationLimits.Parse(new[]{"ScanSeconds=4"}).Valid || StationLimits.Parse(new[]{"ScanSeconds=121"}).Valid)return false;
            var custom=StationLimits.Parse(new[]{"RecordingSeconds=35","ScanSeconds=12"});
            var roundTrip=StationLimits.Parse(custom.Lines());
            if(!custom.Valid || roundTrip.RecordingSeconds!=35 || roundTrip.ScanSeconds!=12)return false;

            // Exercise the START handler without opening a live decoder or serial port.
            limits.SbcDecoder=Path.Combine(Path.GetDirectoryName(stationFile),Guid.NewGuid()+".exe");
            handle=0;gattReady=armed=true;
            BeginRun(limits.Order());
            EnterStep(8,false);
            due=0;
            DateTime before=DateTime.UtcNow;
            OnPacket(0,Encoding.ASCII.GetBytes("START"));
            if(toneEnd<before.AddSeconds(120) || toneEnd>DateTime.UtcNow.AddSeconds(120))return false;
            PollFactory();
            if(voiceStopRequested || waveView.TimeText!="已录 0:00.00")return false;
            var packet=new byte[212];
            for(int offset=8;offset<packet.Length;offset+=68) {
                packet[offset]=0x9c;packet[offset+1]=0x31;packet[offset+2]=0x1e;packet[offset+3]=0x47;
            }
            OnPacket(0,packet);
            PollFactory();
            if(capture.Received!=3 || waveView.TimeText!="已录 0:00.02")return false;
            toneEnd=DateTime.UtcNow.AddSeconds(-1);
            PollFactory();
            return voiceStopRequested && voiceStopSent;
        }

        internal bool TestVoiceDetails() {
            target="112233AABBCC";
            handle=0;gattReady=armed=true;
            limits.SbcDecoder=Path.Combine(recordDir,"missing-decoder.exe");
            BeginRun(limits.Order());

            EnterStep(8);
            capture.Lost=7;
            CompleteVoice("语音启动超时");
            CompleteVoice();

            EnterStep(8,false);
            capture.Feed(Encoding.ASCII.GetBytes("START"));
            var packet=new byte[76];
            packet[8]=0x9c;packet[9]=0x31;packet[10]=0x1e;packet[11]=0x47;
            capture.Feed(packet);
            capture.Feed(Encoding.ASCII.GetBytes("AUDIOEND"));
            CompleteVoice();

            string[] files=Directory.GetFiles(recordDir,runId+"_voice_*.txt");
            if(files.Length!=2)return false;
            var mic=Array.Find(files,f=>File.ReadAllText(f).Contains("kind=mic_1khz"));
            var recording=Array.Find(files,f=>File.ReadAllText(f).Contains("kind=recording"));
            if(mic==null || recording==null)return false;
            string first=File.ReadAllText(mic),second=File.ReadAllText(recording);
            return first.Contains("frames_missing=7") && first.Contains("error=语音启动超时") &&
                second.Contains("frames_received=1") && second.Contains("received_audioend=True") &&
                second.Contains("sbc_file="+Path.GetFileNameWithoutExtension(recording)+".sbc") &&
                File.Exists(Path.ChangeExtension(recording,".sbc")) &&
                !File.Exists(Path.Combine(recordDir,"history.csv"));
        }

        static void CheckMicLimit(List<MicFailure> failures,AudioField field,string reason,double measured,
            double limit,bool minimum,string unit,string format="F1") {
            if(minimum?measured>=limit:measured<=limit)return;
            var culture=CultureInfo.CurrentCulture;
            string value=measured.ToString(format,culture), threshold=limit.ToString(format,culture);
            if(Double.Parse(threshold,culture)!=limit)threshold=limit.ToString("R",culture);
            double displayedValue=Double.Parse(value,culture);
            if(minimum?displayedValue>=limit:displayedValue<=limit)value=measured.ToString("R",culture);
            string detail=reason+"（"+value+" "+unit+"，要求 "+(minimum?"≥ ":"≤ ")+threshold+" "+unit+"）";
            failures.Add(new MicFailure(field,reason,detail));
        }

        string ShowMicResult(AudioMetrics metrics,string error,string analysisError,string measurements,out string result) {
            if(metrics!=null) measurements+=String.Format("；{0:F1} Hz，{1:F1} dBFS，SNR {2:F1} dB，THD {3:F2}%",
                metrics.Frequency,metrics.Amplitude,metrics.Snr,metrics.Thd);
            if(error!=null || voiceStoppedEarly || !toneCompleted || !capture.Ended) {
                string reason=error??(!toneCompleted || voiceStoppedEarly?"1 kHz 测试音未完整播放":"未收到录音结束回报");
                result=reason+"；"+measurements;
                Set(8,"未完成",result);
                return "未完成";
            }

            // These checks supply both the verdict and the measured limits shown to the operator.
            var failures=new List<MicFailure>();
            CheckMicLimit(failures,AudioField.Received,capture.Received==0?"未收到有效音频帧":"有效帧不足",
                capture.Received,MicMinReceivedFrames,true,"帧","F0");
            CheckMicLimit(failures,AudioField.Invalid,"存在无效帧",capture.Invalid,0,false,"帧","F0");
            if(capture.Received!=0 || capture.Lost!=0)
                CheckMicLimit(failures,AudioField.Loss,"丢帧率超限",capture.Loss,limits.LossMax,false,"%");
            if(metrics!=null && limits.Confirmed) {
                CheckMicLimit(failures,AudioField.Frequency,"频率偏低",metrics.Frequency,limits.FreqMin,true,"Hz");
                CheckMicLimit(failures,AudioField.Frequency,"频率偏高",metrics.Frequency,limits.FreqMax,false,"Hz");
                CheckMicLimit(failures,AudioField.Amplitude,"幅值偏低",metrics.Amplitude,limits.AmpMin,true,"dBFS");
                CheckMicLimit(failures,AudioField.Amplitude,"幅值偏高",metrics.Amplitude,limits.AmpMax,false,"dBFS");
                CheckMicLimit(failures,AudioField.Snr,"信噪比不足",metrics.Snr,limits.SnrMin,true,"dB");
                CheckMicLimit(failures,AudioField.Thd,"总谐波失真超限",metrics.Thd,limits.ThdMax,false,"%","F2");
            }
            if(!limits.Confirmed)measurements+="；未标定，丢帧参考上限 "+limits.LossMax+"%";
            if(analysisError!=null)measurements="语音分析失败（"+analysisError+"）；"+measurements;
            if(failures.Count==0) {
                string state=metrics==null?"未完成":!limits.Confirmed?"已测":"PASS";
                result=measurements;
                Set(8,state,result);
                return state;
            }

            foreach(var failure in failures)audioValues[(int)failure.Field].BackColor=ProjectStatusColor("FAIL");
            var details=failures.ConvertAll(failure=>failure.Detail);
            details.Add(measurements);
            result=String.Join("；",details);
            string summary=failures.Count==1?failures[0].Detail:String.Join("、",failures.ConvertAll(failure=>failure.Reason));
            Set(8,"FAIL",summary+"；"+measurements);
            rows[8].ToolTipText=String.Join(Environment.NewLine,details);
            return "FAIL";
        }

        void CompleteVoice(string error=null) {
            StopTone();CloseLiveWave();
            if(step!=8 || capture==null || !factoryRunning)return;
            DateTimeOffset endedAt=DateTimeOffset.Now;
            string transport=String.Format("有效 {0} / 缺失 {1} / 无效 {2} / 丢帧 {3:F1}%",
                capture.Received,capture.Lost,capture.Invalid,capture.Loss);
            AudioMetrics metrics=null;
            double[] decoded=null;
            string analysisError=null;
            string basename=runId+"_voice_"+endedAt.ToString("HHmmss_fff",CultureInfo.InvariantCulture);
            string basis=Path.Combine(recordDir,basename);
            for(int suffix=2;File.Exists(basis+".txt") || File.Exists(basis+".sbc") || File.Exists(basis+".wav");suffix++)
                basis=Path.Combine(recordDir,basename+"_"+suffix.ToString(CultureInfo.InvariantCulture));
            string sbcFile="",wavFile="";
            if(capture.Received>0) {
                try {
                    Directory.CreateDirectory(recordDir);
                    capture.Save(basis+".sbc");
                    sbcFile=Path.GetFileName(basis+".sbc");
                    decoded=AudioMetrics.DecodeWaveform(limits.SbcDecoder,basis+".sbc",basis+".wav");
                    wavFile=Path.GetFileName(basis+".wav");
                    if(toneTest)metrics=AudioMetrics.Analyze(decoded);
                } catch(Exception ex){analysisError=ex.Message;WriteLog("录音分析："+ex.Message);}
            }
            if(decoded!=null)waveView.SetRecording(decoded);
            else waveView.SetLiveElapsed(-1);
            ShowAudioMetrics(capture,metrics);
            string result=transport;
            string state;
            if(toneTest) {
                state=ShowMicResult(metrics,error,analysisError,transport,out result);
            } else {
                state=error!=null || !capture.Ended || decoded==null?"未完成":"已录音";
            }
            string saveError=null;
            try {SaveVoiceDetails(basis,endedAt,state,result,error,analysisError,metrics,sbcFile,wavFile);}
            catch(Exception ex) {saveError="语音明细保存失败："+ex.Message;WriteLog(saveError);}
            CompleteStep();
            if(!toneTest) {
                status.Text=error!=null?error:!waveView.HasRecording?"录音结束，未生成 WAV":"录音结束，可回放";
            }
            if(saveError!=null)status.Text+="；"+saveError;
        }
        void AbortFactory(string reason) {
            if(!factoryRunning)return;
            needsReconnect=true;
            if(step==8 && capture!=null) CompleteVoice(reason);
            if(step>1) {
                if(rows[step].SubItems[1].Text=="测试中")Set(step,"未完成",reason);
                ClearProjectSelection(rows[step]);
            }
            WriteLog(reason);
            FinishFactory();
            status.Text=reason;
        }
        bool IsPartialRun() {
            if(testOrder==null || testOrder.Length==0 || completedTests.Count!=testOrder.Length) return true;
            return Array.Exists(testOrder,op=>{
                string state=rows[op].SubItems[1].Text;
                return state!="PASS" && state!="FAIL" && (op!=2 || state!=VersionReadState);
            });
        }
        string OverallResult() {
            if(!limits.Confirmed)return "DEBUG";
            if(IsPartialRun())return "PARTIAL";
            if(Array.IndexOf(testOrder,3)>=0 && requiredKeys!=29) return "PARTIAL";
            return Array.Exists(testOrder,op=>rows[op].SubItems[1].Text=="FAIL")?"FAIL":"PASS";
        }
        IEnumerable<string[]> RunRows() {
            string overall=OverallResult();
            foreach(int op in testOrder??new int[0]) {
                var row=rows[op];
                string result=op==8?row.ToolTipText.Replace(Environment.NewLine,"；"):row.SubItems[2].Text;
                yield return new[]{runId,limits.Station,limits.Operator,target,chipid,sim,version,overall,row.Text,row.SubItems[1].Text,result};
            }
        }
        void FinishFactory() {
            if(!factoryRunning)return;
            queuedTests.Clear();
            factoryRunning=false;due=0;step=0;StopTone();CloseLiveWave();
            status.Text="厂测总结果 "+OverallResult()+"；已完成 "+completedTests.Count+"/"+testOrder.Length+" 个项目";
            try {
                Directory.CreateDirectory(recordDir);
                string path=Path.Combine(recordDir,"history.csv");
                var existing=ReadHistory();
                var all=new List<string[]>(existing);
                all.AddRange(RunRows());
                string temp=path+"."+Guid.NewGuid().ToString("N")+".tmp";
                try {
                    using(var w=new StreamWriter(temp,false,new UTF8Encoding(true))) {
                        w.WriteLine(String.Join(",",HistoryColumns));
                        foreach(var values in all) w.WriteLine(String.Join(",",Array.ConvertAll(values,Quote)));
                    }
                    if(File.Exists(path)) File.Replace(temp,path,null);
                    else File.Move(temp,path);
                } finally { if(File.Exists(temp)) File.Delete(temp); }
            } catch(Exception ex){MessageBox.Show("保存记录失败："+ex.Message);}
            UpdateControls();
        }
    }
}
