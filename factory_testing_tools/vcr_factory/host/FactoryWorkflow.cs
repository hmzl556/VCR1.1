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
        bool gattReady, factoryRunning, armed, needsReconnect, irSent, irSeen, keyTestReady;
        bool toneTest, toneCompleted, voiceStoppedEarly, voiceStopRequested, voiceStopSent;
        bool irBridgeAck, irBridgeReady;
        int irHz;
        string irResult="";
        string irTxError="";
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
                case 4:Set(op,"测试中","等待 CAT1 电源域稳定");break;
                case 6:Set(op,"测试中","探测 230400/115200/9600");break;
                case 7:Set(op,"测试中","读取本次 AT+ECICCID");sim="";break;
                case ChipIdTest:Set(op,"测试中","读取芯片 Flash UUID");chipid="";break;
                case 11:
                case 5:Set(op,"测试中","等待红外工装 B 就绪");due=0;irSent=irSeen=irTxAck=irBridgeAck=irBridgeReady=false;irHz=0;irResult=irTxError="";break;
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
        void FinishIr() {
            bool pass=irSeen && irTxAck && irBridgeReady && irHz>0 && irResult==(step==5?limits.IrK1:limits.IrK2);
            string result=irTxError!=""?irTxError:irResult+(irHz>0?" @ "+irHz+" Hz":"");
            Set(step,pass?"PASS":"FAIL",result);
            CompleteStep();
        }
        void RecordIrTransmission(bool accepted,string failure) {
            if(irTxAck || irTxError!="")return;
            irTxAck=accepted;
            if(!accepted)irTxError=failure;
            if(irSeen)FinishIr();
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
            if((step==5||step==11) && !irSent && due==0) {irSent=true;Send("AT+VCRIRB");return;}
            if(due!=0){byte op=due;due=0;SendFactory(op);}
        }
        void FactoryAck(string cmd,bool ok) {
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
            if(cmd=="AT+VCRIRB") {
                if(ok){irBridgeAck=true;if(irBridgeReady)due=(byte)step;}
                else FailStep("Dongle 红外捕获初始化失败");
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
            if(factoryRunning && (step==5||step==11) && irSent && !irBridgeReady && line.StartsWith("+VCRIRREADY:") && Int32.TryParse(line.Substring(12),out h) && h>0 && h<=65535){
                irBridgeReady=true;if(irBridgeAck)due=(byte)step;Set(step,"测试中","红外工装 B 已就绪，等待实际红外信号");
            }
            if(factoryRunning && (step==5||step==11) && irBridgeReady && line.StartsWith("+VCRIRHZ:") && Int32.TryParse(line.Substring(9),out h) && h>=20000 && h<=60000)irHz=h;
            if(factoryRunning && (step==5||step==11) && line.StartsWith("+VCRIR:")) {
                if(!irBridgeReady){FailStep("红外工装 B 未就绪: "+line.Substring(7));return;}
                if(!irBridgeAck || due!=0){FailStep("红外工装 B 在遥控器发码前返回: "+line.Substring(7));return;}
                irSeen=true;irResult=line.Substring(7);
                if(irTxAck || irTxError!="")FinishIr();
            }
        }
        bool irTxAck;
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
                    string failure="遥控器返回错误 "+p[4];
                    if(step==5 || step==11)RecordIrTransmission(false,failure);
                    else FailStep(failure);
                    return;
                }
                if(op==0x83 && step==3 && keyTestReady && n==1 && p[4]>=1 && p[4]<=29) {
                    uint bit=1u<<(p[4]-1);
                    if((requiredMask&bit)!=0 && (keyMask&bit)==0){keyMask|=bit;keyCount++;UpdateKeyDisplay();}
                    Set(3,keyCount==requiredKeys?"PASS":"测试中",KeyTestResult());
                    if(keyCount==requiredKeys)CompleteStep();return;
                }
                if(op!=step)return;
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
                    case 4: if(n==2){int mv=p[4]|p[5]<<8;Set(4,!limits.Confirmed?"已测":mv>=limits.BatMin && mv<=limits.BatMax?"PASS":"FAIL",mv+" mV");CompleteStep();}break;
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
                    case 11:
                    case 5: if(n==1)RecordIrTransmission(p[4]==1,"遥控器拒绝发码");break;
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
            testOrder=new[]{2,3,4,6,7,ChipIdTest,5,11,8};completedTests.Clear();factoryRunning=true;EnterStep(1);
            OnPacket(0,new byte[]{0xF7,0x56,0x46,1});
            // Old Dongle diagnostic events are not test results or workflow dependencies.
            OnLine("+VCRPAIRERR:0,SMP,08");OnLine("+VCRPAIR:0,FAIL");
            if(!armed || !factoryRunning || step!=0 || due!=0 || completedTests.Count!=0)return false;
            // Idle polling must not schedule version; a manual choice may start
            // any enabled project, including one that is not first in the list.
            PollFactory();if(step!=0 || due!=0)return false;
            limits.Confirmed=true;
            StartManualTest(4);if(step!=4 || due!=4)return false;
            OnPacket(0,new byte[]{0xF7,0x56,0x46,4,0x8A,0x0F});
            if(step!=0 || due!=0 || !completedTests.Contains(4))return false;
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
            handle=0;gattReady=true;armed=true;factoryRunning=true;testOrder=new[]{5,11};completedTests.Clear();
            limits.IrK1="NEC,51,DC";limits.IrK2="RC6,26,0C";StartManualTest(5);irSent=true;
            FactoryAck("AT+VCRIRB",true);
            if(due!=0 || irBridgeReady)return false;
            FactoryLine("+VCRIRREADY:1");if(due!=5 || !irBridgeReady)return false;
            due=0;
            OnPacket(0,new byte[]{0xF7,0x56,0x46,5,1});
            FactoryLine("+VCRIRHZ:38000");FactoryLine("+VCRIR:NEC,51,DC");
            if(rows[5].SubItems[1].Text!="PASS" || irHz!=38000 || step!=0 || due!=0 || !completedTests.Contains(5))return false;
            StartManualTest(11);if(step!=11 || due!=0 || irBridgeReady)return false;
            irSent=true;FactoryAck("AT+VCRIRB",true);FactoryLine("+VCRIRREADY:2");
            if(due!=11)return false;
            due=0;
            OnPacket(0,new byte[]{0xF7,0x56,0x46,11,1});FactoryLine("+VCRIRHZ:36000");FactoryLine("+VCRIR:RC6,26,0C");
            if(step!=0 || due!=0 || !completedTests.Contains(11) || rows[11].SubItems[1].Text!="PASS")return false;
            StartManualTest(5);irSent=true;
            FactoryAck("AT+VCRIRB",true);FactoryLine("+VCRIRREADY:3");
            due=0;
            OnPacket(0,new byte[]{0xF7,0x56,0x46,5,0});
            if(step!=5 || completedTests.Contains(5))return false;
            FactoryLine("+VCRIR:TIMEOUT");
            bool ok=step==0 && completedTests.Contains(5) && rows[5].SubItems[2].Text=="遥控器拒绝发码";
            factoryRunning=false;handle=-1;return ok;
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
            if(limits.RecordingSeconds!=120 || limits.TimeoutSeconds!=20 || !limits.Confirmed ||
                !limits.Valid || StationLimits.Parse(new[]{"RecordingSeconds=121"}).Valid)return false;
            var custom=StationLimits.Parse(new[]{"RecordingSeconds=35"});
            if(!custom.Valid || StationLimits.Parse(custom.Lines()).RecordingSeconds!=35)return false;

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
