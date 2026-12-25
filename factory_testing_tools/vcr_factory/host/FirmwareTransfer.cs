using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.IO.Ports;
using System.Text;
using System.Text.RegularExpressions;

namespace VcrFactory {
    internal sealed class FirmwareOperation {
        public readonly char Code;
        public readonly uint Address;
        readonly byte[] bytes;
        public int ProgressUnits {
            get {return Code=='P'?8:1;}
        }

        public FirmwareOperation(char code,uint address,byte[] source=null,int offset=0,int length=0) {
            Code=code;
            Address=address;
            bytes=new byte[length];
            if(length!=0)Array.Copy(source,offset,bytes,0,length);
        }

        public string Command(uint sequence) {
            string body=sequence.ToString("X8")+","+Code+","+Address.ToString("X8")+","+
                BitConverter.ToString(bytes).Replace("-","");
            return "AT+VCRPG="+body+","+Crc(body).ToString("X8");
        }

        public byte[] PageFrame(uint sequence) {
            var frame=new byte[14+bytes.Length];
            frame[0]=0xA5;
            frame[1]=0x5A;
            WriteUInt32(frame,2,sequence);
            WriteUInt32(frame,6,Address);
            Array.Copy(bytes,0,frame,10,bytes.Length);
            WriteUInt32(frame,10+bytes.Length,Crc(frame,2,bytes.Length+8));
            return frame;
        }

        internal static FirmwareOperation VerifyImage(uint address,byte[] image,int span) {
            var parameters=new byte[8];
            WriteUInt32(parameters,0,(uint)span);
            WriteUInt32(parameters,4,FlashCrc(image,span));
            return new FirmwareOperation('C',address,parameters,0,parameters.Length);
        }

        static void WriteUInt32(byte[] buffer,int offset,uint value) {
            for(int i=0;i<4;i++)buffer[offset+i]=(byte)(value>>(8*i));
        }

        internal static uint FlashCrc(byte[] data,int length) {
            // The BARROT FLM uses CRC-32/MPEG-2, with aligned flash ranges.
            uint crc=UInt32.MaxValue;
            for(int i=0;i<length;i++) {
                crc^=(uint)data[i]<<24;
                for(int bit=0;bit<8;bit++)
                    crc=(crc<<1)^((crc&0x80000000u)!=0?0x04C11DB7u:0u);
            }
            return crc;
        }

        internal static uint Crc(string text) {
            byte[] data=Encoding.ASCII.GetBytes(text);
            return Crc(data,0,data.Length);
        }

        static uint Crc(byte[] data,int offset,int count) {
            uint crc=UInt32.MaxValue;
            for(int i=offset;i<offset+count;i++) {
                crc^=data[i];
                for(int bit=0;bit<8;bit++)crc=(crc>>1)^((crc&1)!=0?0xEDB88320u:0u);
            }
            return ~crc;
        }
    }

    internal partial class MainForm {
        const string FirmwareProbe="AT+VCRPG?", FirmwarePins="AT+VCRPG!";
        const int FirmwareProbePollMs=100, FirmwareProbeStable=2;
        const uint FirmwareWireFailure=0x00000008, FirmwareStopped=0x00001000, FirmwareProtocolFailure=0x00004000;
        static readonly Regex FirmwareReply=new Regex(@"^\+VCRPG:([0-9A-F]{8}),([0-9A-F]{8})$");
        static readonly Regex FirmwarePinsReply=new Regex(@"^\+VCRPG:PINS,RESET=([01]),CLK=([01]),DIO=([01]),HOLD=([01])$");
        readonly Stopwatch firmwareClock=new Stopwatch();
        FactoryFirmware importedFirmware;
        List<FirmwareOperation> firmwareOperations;
        FirmwareOperation firmwareCurrent;
        enum FirmwareBaud { Idle, AwaitOk, AwaitFast, Active, AwaitSlow }
        FirmwareBaud firmwareBaud;
        readonly Dictionary<char,long> firmwareStageTicks=new Dictionary<char,long>();
        long firmwareStageStart;
        uint firmwareEndMask;
        string firmwareEndDetail;
        int firmwareRate;
        bool firmwareHighRate,firmwareRateFallback;
        bool firmwareSupported,firmwareProbeReply,firmwareStopRequested,firmwareGotReply;
        bool firmwareArmed,firmwareProbeTriggered,firmwareAutoWait,serialReconnecting;
        int firmwareProbeHighSamples;
        int firmwareOperationIndex,firmwarePlanUnits,firmwareDoneUnits;
        uint firmwareSequence,firmwareReplyMask;
        DateTime firmwareDeadline,firmwareNextProbePoll,firmwareReconnectAt,firmwareReconnectLogAt;
        string firmwareLinkTrace="",firmwareReconnectPort="";

        void BeginFirmware() {
            if(!firmwareStart.Enabled)return;
            firmwareArmed=firmwareAutoWait=true;
            firmwareProbeTriggered=false;
            firmwareProbeHighSamples=0;
            firmwareNextProbePoll=DateTime.MinValue;
            firmwareStopRequested=false;
            ShowFirmwareDetails("");
            firmwareProgress.UpdateProgress("等待探针接触目标",0);
            UpdateFirmwareSerialControls(port!=null && port.IsOpen);
        }

        void CancelFirmwareWait() {
            if(!firmwareArmed)return;
            firmwareArmed=firmwareAutoWait=false;
            firmwareProbeTriggered=false;
            firmwareProbeHighSamples=0;
            firmwareNextProbePoll=DateTime.MinValue;
            firmwareReconnectPort="";
            serialReconnecting=false;
            if(port!=null && pending==FirmwarePins) {try {port.DiscardInBuffer();} catch {}}
            pending="";
            firmwareProgress.UpdateProgress("",0);
            ShowFirmwareDetails("");
            UpdateFirmwareSerialControls(port!=null && port.IsOpen);
        }

        void PollArmedFirmware(DateTime now) {
            if(!firmwareArmed || pending.Length!=0 || now<firmwareNextProbePoll)return;
            try {
                pending=FirmwarePins;
                firmwareProbeTriggered=false;
                deadline=now.AddSeconds(1);
                firmwareNextProbePoll=now.AddMilliseconds(FirmwareProbePollMs);
                port.Write(FirmwarePins+"\r");
            } catch(Exception ex) {
                if(IsSerialPortLoss(ex))LoseArmedPort(ex);
                else {WriteLog(ErrorDetail(ex));ClosePort();}
            }
        }

        static bool IsSerialPortLoss(Exception ex) {
            return ex is InvalidOperationException || ex is UnauthorizedAccessException ||
                ex is IOException || ex is ObjectDisposedException;
        }

        // Probe contact/separation can briefly reset CH340; reopen the same port instead of losing the session.
        void DropPortForReconnect(Exception ex,string message) {
            WriteLog(message+"："+ex.Message);
            if(port!=null) {
                firmwareReconnectPort=port.PortName;
                try {port.Dispose();} catch {}
                port=null;
            }
            pending="";
            serialReconnecting=true;
            firmwareReconnectAt=DateTime.UtcNow;
            firmwareReconnectLogAt=DateTime.MinValue;
        }

        void LoseArmedPort(Exception ex) {
            if(!firmwareArmed)return;
            DropPortForReconnect(ex,"等待期间串口中断，自动重连后继续等待");
            firmwareProbeTriggered=false;
            firmwareProbeHighSamples=0;
            firmwareProgress.UpdateProgress("等待探针接触目标（串口重连中）",0);
            UpdateControls();
        }

        void LoseIdlePort(Exception ex) {
            DropPortForReconnect(ex,"串口瞬断，自动重连 Dongle");
            ready=identity=false;
            firmwareSupported=firmwareProbeReply=false;
            UpdateControls();
        }

        bool CanReconnectIdle() {
            return mainTabs.SelectedTab==firmwareTab && firmwareOperations==null &&
                !scanning && !connecting && handle<0 && !factoryRunning && !closingAfterDisconnect &&
                disconnectEnd==DateTime.MinValue;
        }

        bool TryRecoverSerial(Exception ex) {
            if(!IsSerialPortLoss(ex))return false;
            if(firmwareArmed) {LoseArmedPort(ex);return true;}
            if(CanReconnectIdle()) {LoseIdlePort(ex);return true;}
            return false;
        }

        void PollSerialReconnect(DateTime now) {
            if(!serialReconnecting || (firmwareReconnectPort.Length==0) || now<firmwareReconnectAt)return;
            firmwareReconnectAt=now.AddMilliseconds(100);
            SerialPort restored=null;
            try {
                restored=new SerialPort(firmwareReconnectPort,115200,Parity.None,8,StopBits.One);
                restored.ReadTimeout=100;restored.WriteTimeout=1000;restored.Handshake=Handshake.None;
                restored.Open();restored.DiscardInBuffer();
                port=restored;buffer=new WireBuffer();pending="";serialReconnecting=false;
                if(firmwareArmed) {
                    ready=identity=firmwareSupported=true;
                    firmwareProbeTriggered=false;firmwareProbeHighSamples=0;firmwareNextProbePoll=now;
                    tick.Interval=50;
                    firmwareProgress.UpdateProgress("等待探针接触目标",0);
                    WriteLog("串口重连成功，继续等待探针接触");
                } else {
                    ready=identity=false;firmwareSupported=firmwareProbeReply=false;firmwareHighRate=false;dongleVersion=null;
                    WriteLog("串口重连成功，重新识别 Dongle");
                    status.Text="识别 Dongle…";
                    Send("AT+VCRFT?");
                }
                UpdateControls();
            } catch(Exception ex) {
                if(restored!=null) {try {restored.Dispose();} catch {}}
                if(now>=firmwareReconnectLogAt) {
                    firmwareReconnectLogAt=now.AddSeconds(1);
                    WriteLog("等待串口恢复："+ex.Message);
                }
            }
        }

        static bool TryParseFirmwareProbe(string line,out bool reset,out bool hold) {
            reset=hold=false;
            Match reply=FirmwarePinsReply.Match(line??"");
            if(!reply.Success)return false;
            reset=reply.Groups[1].Value=="1";
            hold=reply.Groups[4].Value=="1";
            return true;
        }

        static bool FirmwareProbeReady(bool reset,bool hold,ref int highSamples) {
            if(!reset && !hold) {highSamples=0;return false;}
            highSamples=hold?FirmwareProbeStable:highSamples+1;
            return highSamples>=FirmwareProbeStable;
        }

        // Floating probe lines can read high without a target; only a real SWD connect (B success) commits to erasing.
        static bool FirmwareConnectRetry(bool autoWait,uint mask) {
            return autoWait && mask==0x20;
        }

        void RetryFirmwareWait() {
            firmwareClock.Stop();
            firmwareOperations=null;
            firmwareCurrent=null;
            firmwareBaud=FirmwareBaud.Idle;
            firmwareStopRequested=false;
            firmwareRateFallback=false;
            firmwareEndMask=0;
            firmwareEndDetail=null;
            firmwareArmed=true;
            firmwareProbeTriggered=false;
            firmwareProbeHighSamples=0;
            firmwareNextProbePoll=DateTime.UtcNow.AddMilliseconds(500);
            tick.Interval=50;
            firmwareProgress.UpdateProgress("等待探针接触目标",0);
            ShowFirmwareDetails("");
            WriteLog("未检测到目标，继续等待探针接触");
            UpdateFirmwareSerialControls(port!=null && port.IsOpen);
        }

        void StartFirmwareTransfer() {
            WriteLog("检测到探针接触，开始烧录");
            firmwareArmed=false;
            firmwareProbeTriggered=false;
            firmwareProbeHighSamples=0;
            firmwareReconnectPort="";
            firmwareOperations=importedFirmware.Operations();
            firmwareSequence=BitConverter.ToUInt32(Guid.NewGuid().ToByteArray(),0);
            firmwareOperationIndex=0;
            firmwareDoneUnits=0;
            firmwarePlanUnits=0;
            foreach(FirmwareOperation operation in firmwareOperations)firmwarePlanUnits+=operation.ProgressUnits;
            firmwareStopRequested=false;
            ShowFirmwareDetails("");
            if(!firmwareAutoWait)firmwareProgress.UpdateProgress("切换烧录串口速率",0);
            firmwareClock.Restart();
            firmwareStageTicks.Clear();
            firmwareRateFallback=false;
            tick.Interval=10;
            StartFirmwareLink(firmwareHighRate?921600:460800);
        }

        void StartFirmwareLink(int rate) {
            firmwareRate=rate;
            firmwareCurrent=new FirmwareOperation('H',0);
            firmwareBaud=FirmwareBaud.AwaitOk;
            firmwareDeadline=DateTime.UtcNow.AddSeconds(4);
            try {port.Write(rate==921600?"AT+VCRPG^\r":"AT+VCRPG>\r");}
            catch(Exception ex) {WriteLog(ErrorDetail(ex));FinishFirmware(FirmwareWireFailure,ex.Message);ClosePort();}
            UpdateControls();
        }

        void RequestFirmwareStop() {
            if(firmwareArmed) {CancelFirmwareWait();return;}
            if(firmwareOperations==null || firmwareCurrent.Code=='F')return;
            firmwareStopRequested=true;
            firmwareProgress.UpdateProgress(firmwareAutoWait?"正在取消等待":"正在停止",firmwareProgress.Percent);
            UpdateControls();
        }

        void SendFirmwareOperation(FirmwareOperation operation) {
            firmwareCurrent=operation;
            firmwareGotReply=false;
            firmwareReplyMask=0;
            firmwareLinkTrace="";
            firmwareSequence++;
            firmwareDeadline=DateTime.UtcNow.AddSeconds(operation.Code=='E'?75:operation.Code=='T'?1:20);
            firmwareStageStart=firmwareClock.ElapsedTicks;
            if(!firmwareStopRequested && !firmwareAutoWait)firmwareProgress.UpdateProgress(FirmwareStage(operation.Code),firmwareProgress.Percent);
            try {
                if(operation.Code=='P' || operation.Code=='T') {
                    byte[] frame=operation.PageFrame(firmwareSequence);
                    port.Write(frame,0,frame.Length);
                } else port.Write(operation.Command(firmwareSequence)+"\r");
            }
            catch(Exception ex) {
                WriteLog(ErrorDetail(ex));
                FinishFirmware(FirmwareWireFailure,ex.Message);
                ClosePort();
                return;
            }
            UpdateControls();
        }

        bool HandleFirmwareLine(string line) {
            if(pending==FirmwareProbe) {
                if(line=="+VCRPG:5,A02,512,CHIP_ERASE,CRC32,921600")firmwareHighRate=firmwareProbeReply=true;
                else if(line=="+VCRPG:4,A02,512,CHIP_ERASE,CRC32,460800")firmwareProbeReply=true;
                else if(line=="OK" || line.StartsWith("ERROR:",StringComparison.Ordinal)) {
                    pending="";
                    firmwareSupported=line=="OK" && firmwareProbeReply;
                    UpdateControls();
                }
                return true;
            }
            if(firmwareArmed) {
                if(pending!=FirmwarePins)return true;
                bool reset,hold;
                if(TryParseFirmwareProbe(line,out reset,out hold)) {
                    firmwareProbeTriggered=FirmwareProbeReady(reset,hold,ref firmwareProbeHighSamples);
                    return true;
                }
                if(line=="OK") {
                    pending="";
                    bool trigger=firmwareProbeTriggered;
                    firmwareProbeTriggered=false;
                    if(trigger)StartFirmwareTransfer();
                    return true;
                }
                if(line.StartsWith("ERROR:",StringComparison.Ordinal)) {
                    pending="";
                    WriteLog("Dongle 不支持探针检测，直接开始烧录："+line);
                    StartFirmwareTransfer();
                }
                return true;
            }
            if(firmwareOperations==null)return false;
            if(firmwareBaud!=FirmwareBaud.Active) {
                if(firmwareBaud==FirmwareBaud.AwaitOk && line=="OK") {
                    firmwareBaud=FirmwareBaud.AwaitFast;
                    SetFirmwareBaud(firmwareRate);
                    if(firmwareOperations!=null && firmwareRate==921600 && firmwareBaud==FirmwareBaud.AwaitFast)
                        firmwareDeadline=DateTime.UtcNow.AddSeconds(1);
                } else if(firmwareBaud==FirmwareBaud.AwaitFast && line=="+VCRPG:FAST") {
                    firmwareBaud=FirmwareBaud.Active;
                    FirmwareOperation next=firmwareOperations[0];
                    if(firmwareRate==921600) {
                        var payload=new byte[1024];
                        new Random(1601).NextBytes(payload);
                        next=new FirmwareOperation('T',0,payload,0,payload.Length);
                    }
                    SendFirmwareOperation(firmwareStopRequested?new FirmwareOperation('X',0):next);
                } else if(firmwareBaud==FirmwareBaud.AwaitSlow && line=="+VCRPG:SLOW") {
                    if(firmwareRateFallback && firmwareRate==921600 && !firmwareStopRequested)StartFirmwareLink(460800);
                    else if(FirmwareConnectRetry(firmwareAutoWait,firmwareEndMask))RetryFirmwareWait();
                    else FinishFirmware(firmwareEndMask,firmwareEndDetail);
                } else if(line.StartsWith("ERROR:",StringComparison.Ordinal)) {
                    FinishFirmware(FirmwareProtocolFailure,line);
                    ClosePort();
                }
                return true;
            }
            if(line.StartsWith("+VCRPG:LINK,",StringComparison.Ordinal) ||
                line.StartsWith("+VCRPG:RESET,",StringComparison.Ordinal)) {
                firmwareLinkTrace+=(firmwareLinkTrace.Length==0?"":"\r\n")+line;
                return true;
            }
            Match reply=FirmwareReply.Match(line);
            if(reply.Success) {
                uint seq=UInt32.Parse(reply.Groups[1].Value,NumberStyles.HexNumber,CultureInfo.InvariantCulture);
                if(seq==firmwareSequence) {
                    firmwareGotReply=true;
                    firmwareReplyMask=UInt32.Parse(reply.Groups[2].Value,NumberStyles.HexNumber,CultureInfo.InvariantCulture);
                }
            } else if(line=="OK" && firmwareGotReply) {
                long elapsed;
                firmwareStageTicks.TryGetValue(firmwareCurrent.Code,out elapsed);
                firmwareStageTicks[firmwareCurrent.Code]=elapsed+firmwareClock.ElapsedTicks-firmwareStageStart;
                if(firmwareCurrent.Code=='B' && firmwareReplyMask==0)firmwareAutoWait=false;
                if(firmwareReplyMask!=0 && firmwareRate==921600 && !firmwareStopRequested &&
                    (firmwareCurrent.Code=='T' || firmwareCurrent.Code=='B'))FallbackFirmwareRate(firmwareReplyMask);
                else if(firmwareReplyMask!=0)AwaitNormalBaud(firmwareReplyMask,firmwareLinkTrace);
                else if(firmwareCurrent.Code=='T')SendFirmwareOperation(firmwareStopRequested?
                    new FirmwareOperation('X',0):firmwareOperations[0]);
                else if(firmwareCurrent.Code=='X')AwaitNormalBaud(FirmwareStopped,null);
                else {
                    firmwareOperationIndex++;
                    firmwareDoneUnits+=firmwareCurrent.ProgressUnits;
                    int percent=Math.Min(99,firmwareDoneUnits*100/firmwarePlanUnits);
                    firmwareProgress.UpdateProgress(firmwareProgress.Stage,percent);
                    if(firmwareOperationIndex==firmwareOperations.Count)AwaitNormalBaud(0,null);
                    else if(firmwareStopRequested)SendFirmwareOperation(new FirmwareOperation('X',0));
                    else SendFirmwareOperation(firmwareOperations[firmwareOperationIndex]);
                }
            } else if(line=="OK" || line.StartsWith("ERROR:",StringComparison.Ordinal)) {
                FinishFirmware(FirmwareProtocolFailure,"Dongle 应答无效，请重新连接后重烧。");
                ClosePort();
            }
            return true;
        }

        void FallbackFirmwareRate(uint mask) {
            firmwareRateFallback=true;
            AwaitNormalBaud(mask,firmwareLinkTrace);
        }

        void PollFirmwareTimeout(DateTime now) {
            if(now<firmwareDeadline)return;
            if(firmwareRate==921600 && (firmwareBaud==FirmwareBaud.AwaitFast ||
                (firmwareBaud==FirmwareBaud.Active && firmwareCurrent.Code=='T'))) {
                if(!firmwareStopRequested)FallbackFirmwareRate(FirmwareWireFailure);
                else AwaitNormalBaud(FirmwareStopped,null);
            } else ClosePort();
        }

        void AwaitNormalBaud(uint mask,string detail) {
            firmwareEndMask=mask;
            firmwareEndDetail=detail;
            firmwareBaud=FirmwareBaud.AwaitSlow;
            if(!firmwareAutoWait)firmwareProgress.UpdateProgress("恢复厂测串口速率",firmwareProgress.Percent);
            SetFirmwareBaud(115200);
            UpdateControls();
        }

        void SetFirmwareBaud(int baud) {
            firmwareDeadline=DateTime.UtcNow.AddSeconds(4);
            try {port.BaudRate=baud;}
            catch(Exception ex) {
                WriteLog(ErrorDetail(ex));
                if(baud==921600)FallbackFirmwareRate(FirmwareWireFailure);
                else {EndInterruptedFirmware(ex.Message);ClosePort();}
            }
        }

        void EndInterruptedFirmware(string detail) {
            uint mask=FirmwareWireFailure;
            if(firmwareBaud==FirmwareBaud.AwaitSlow) {
                if(firmwareEndMask!=0)mask=firmwareEndMask;
                string state=firmwareEndMask==0?"目标已校验并复位，未确认串口恢复至 115200。":"未确认串口恢复至 115200。";
                detail=String.Join("\r\n",Array.FindAll(new[]{firmwareEndDetail,state,detail},s=>!String.IsNullOrEmpty(s)));
            }
            FinishFirmware(mask,detail);
        }

        void FinishFirmware(uint mask,string detail) {
            if(firmwareOperations==null)return;
            firmwareClock.Stop();
            string result=FirmwareResult(mask);
            firmwareProgress.UpdateProgress(mask==0?result:mask==FirmwareStopped?"已停止":"烧录失败",
                mask==0?100:firmwareProgress.Percent);
            string firmwareDetails=String.Format(CultureInfo.InvariantCulture,
                "{0}\r\n擦除方式 512 KB 全擦\r\n失败掩码 0x{1:X8}\r\n阶段 {2}\r\n地址 0x{3:X8}\r\n软件版本 {4}\r\nSHA256 {5}\r\n耗时 {6:F1} 秒",
                result,mask,FirmwareStage(firmwareCurrent.Code),firmwareCurrent.Address,
                importedFirmware.Version,importedFirmware.Sha256,firmwareClock.Elapsed.TotalSeconds);
            firmwareDetails+="\r\n烧录串口 "+firmwareRate+" baud"+(firmwareRateFallback?"（921600 预检回退）":"");
            foreach(char stage in "BEPCF") {
                long elapsed;
                if(firmwareStageTicks.TryGetValue(stage,out elapsed))
                    firmwareDetails+=String.Format(CultureInfo.InvariantCulture,"\r\n{0}耗时 {1:F1} 秒",
                        FirmwareStage(stage),(double)elapsed/Stopwatch.Frequency);
            }
            if(!String.IsNullOrEmpty(detail))firmwareDetails+="\r\n"+detail;
            firmwareOperations=null;
            firmwareCurrent=null;
            firmwareBaud=FirmwareBaud.Idle;
            firmwareAutoWait=false;
            tick.Interval=50;
            try {
                string directory=Path.Combine(recordDir,"firmware");
                Directory.CreateDirectory(directory);
                string path=Path.Combine(directory,DateTime.Now.ToString("yyyyMMdd_HHmmss_fff",CultureInfo.InvariantCulture)+".txt");
                File.WriteAllText(path,firmwareDetails,Encoding.UTF8);
            } catch(IOException ex) {firmwareDetails+="\r\n记录保存失败 "+ex.Message;}
              catch(UnauthorizedAccessException ex) {firmwareDetails+="\r\n记录保存失败 "+ex.Message;}
            ShowFirmwareDetails(firmwareDetails);
            UpdateControls();
        }

        static string FirmwareStage(char code) {
            switch(code) {
                case 'H': return "切换烧录串口速率";
                case 'T': return "验证高速串口";
                case 'B': return "连接目标并加载 Flash 算法";
                case 'E': return "整片擦除 512 KB";
                case 'P': return "写入固件";
                case 'C': return "目标端 CRC32 校验";
                case 'F': return "复位目标";
                case 'X': return "停止烧录";
                default: return "未知阶段";
            }
        }

        static string FirmwareResult(uint mask) {
            switch(mask) {
                case 0: return "烧录成功";
                case FirmwareWireFailure: return "烧录失败 · 串口断开或超时";
                case 0x20: return "烧录失败 · SWD 连接失败";
                case 0x40: return "烧录失败 · 无法确认目标为 512 KB Flash";
                case 0x80: return "烧录失败 · Flash 算法失败";
                case 0x100: return "烧录失败 · 512 KB 整片擦除失败";
                case 0x200: return "烧录失败 · 页写入失败";
                case 0x400: return "烧录失败 · Flash CRC32 校验失败";
                case 0x800: return "烧录失败 · 目标复位失败";
                case FirmwareStopped: return "操作员已停止烧录";
                default: return "烧录失败 · 串口烧录协议异常";
            }
        }

        static bool TestFirmwareProbeWait() {
            bool reset,hold;
            if(!TryParseFirmwareProbe("+VCRPG:PINS,RESET=1,CLK=0,DIO=1,HOLD=0",out reset,out hold) || !reset || hold)return false;
            if(!TryParseFirmwareProbe("+VCRPG:PINS,RESET=0,CLK=1,DIO=1,HOLD=1",out reset,out hold) || reset || !hold)return false;
            if(TryParseFirmwareProbe("+VCRPG:PINS,RESET=2,CLK=0,DIO=1,HOLD=0",out reset,out hold) ||
                TryParseFirmwareProbe("+VCRPG:PINS,RESET=1,CLK=0,DIO=1,HOLD=0,EXTRA=1",out reset,out hold))return false;
            int samples=0;
            if(FirmwareProbeReady(false,false,ref samples) || samples!=0)return false;
            if(FirmwareProbeReady(true,false,ref samples) || samples!=1)return false;
            if(FirmwareProbeReady(false,false,ref samples) || samples!=0)return false;
            if(FirmwareProbeReady(true,false,ref samples) || samples!=1)return false;
            if(!FirmwareProbeReady(true,false,ref samples) || samples!=FirmwareProbeStable)return false;
            samples=0;
            return FirmwareProbeReady(false,true,ref samples) && samples==FirmwareProbeStable;
        }

        static bool TestFirmwareOperations(FactoryFirmware firmware) {
            var operations=firmware.Operations();
            int verifyStart=operations.FindIndex(op=>op.Code=='C');
            byte[] frame=operations[2].PageFrame(0x12345678u);
            return frame.Length==1038 && frame[0]==0xA5 && frame[1]==0x5A &&
                BitConverter.ToUInt32(frame,2)==0x12345678u && BitConverter.ToUInt32(frame,6)==0x01004000u &&
                BitConverter.ToUInt32(frame,1034)==0xEFF77093u &&
                FirmwareOperation.Crc("123456789")==0xCBF43926u && operations[0].Code=='B' &&
                FirmwareOperation.FlashCrc(Encoding.ASCII.GetBytes("123456789"),9)==0x0376E6E7u &&
                operations[1].Code=='E' && operations[1].Address==0x01000000u &&
                operations.FindLastIndex(op=>op.Code=='E')==1 &&
                operations[2].Code=='P' && operations[2].Address==0x01004000u &&
                operations[3].Address==0x01000000u &&
                verifyStart>2 && operations.FindLastIndex(op=>op.Code=='P')==verifyStart-1 &&
                verifyStart==operations.Count-2 && operations[verifyStart].Address==0x01000000u &&
                operations[verifyStart].Command(1).Contains(",C,01000000,00500000") &&
                operations[operations.Count-1].Code=='F' &&
                operations[0].Command(1).StartsWith("AT+VCRPG=00000001,B,00000000,,",StringComparison.Ordinal);
        }
    }
}
