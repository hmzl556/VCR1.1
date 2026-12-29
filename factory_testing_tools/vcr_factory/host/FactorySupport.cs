using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Media;
using System.Text;
using System.Text.RegularExpressions;

namespace VcrFactory {
    // SDK serial frame: CRLF DATA:hhhh,lll,<binary payload> CRLF.
    // Binary payload may contain CR/LF or arbitrary bytes; never use ReadExisting.
    internal sealed class WireBuffer {
        readonly List<byte> buf=new List<byte>();
        int length=-1, handle=-1;
        bool discard;
        public void Feed(byte[] bytes,int count,Action<string> line,Action<int,byte[]> packet) {
            for(int i=0;i<count;i++) {
                byte c=bytes[i];
                if(length>=0) {
                    buf.Add(c);
                    if(buf.Count==length) {
                        byte[] p=buf.ToArray(); buf.Clear(); length=-1; packet(handle,p);
                    }
                    continue;
                }
                if(c==13 || c==10) {
                    if(!discard && buf.Count>0) line(Encoding.ASCII.GetString(buf.ToArray()));
                    buf.Clear(); discard=false; continue;
                }
                if(discard) continue;
                buf.Add(c);
                if(buf.Count==14 && Encoding.ASCII.GetString(buf.ToArray(),0,5)=="DATA:") {
                    string h=Encoding.ASCII.GetString(buf.ToArray());
                    Match m=Regex.Match(h,@"^DATA:(\d{4}),(\d{3}),$");
                    buf.Clear();
                    if(!m.Success) {discard=true;continue;}
                    handle=Int32.Parse(m.Groups[1].Value); length=Int32.Parse(m.Groups[2].Value);
                    if(length<1 || length>512) {length=-1; discard=true;}
                } else if(buf.Count>512) { buf.Clear();discard=true; }
            }
        }
    }

    internal sealed class StationLimits {
        public int BatMin=3450,BatMax=4200,RssiAverageMin=-65,RssiSamples=20;
        public double AmpMin=-35,AmpMax=-3,FreqMin=950,FreqMax=1050,SnrMin=12,ThdMax=15,LossMax=3;
        public string SbcDecoder="VCRSbcDecode.exe", Station="VCR-01", Operator="";
        public bool Confirmed=false;
        public string Keys="1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29";
        public uint KeyMask(){uint m=0;foreach(string token in Keys.Split(',')){int n;if(!Int32.TryParse(token,out n)||n<1||n>29)return 0;uint bit=1u<<(n-1);if((m&bit)!=0)return 0;m|=bit;}return m;}
        // TestOrder stores the enabled projects and their display order.
        public string TestOrder="13,2,3,4,6,7,5,14,8,12", IrK1="NEC,51,DC", IrK2="RC6,26,0C";
        // Current APP1 sends standard GY/T 407 NEC for both K1 TV power and K2 STB power.
        public string IrTxK1="NEC,51,DC", IrTxK2="NEC,3A,DC";
        public int TimeoutSeconds=20, KeySeconds=180, RecordingSeconds=120, ScanSeconds=30;
        static string MigrateOrder(string value) {
            if(String.IsNullOrEmpty(value))return value;
            var result=new List<string>();
            foreach(string token in value.Split(',')) {
                string t=token.Trim();
                if(t=="11")t=MainForm.IrRecvTest.ToString(CultureInfo.InvariantCulture);
                if(t!="" && !result.Contains(t))result.Add(t);
            }
            return String.Join(",",result.ToArray());
        }
        int[] ParseOrder() {
            var values=new List<int>();
            if(TestOrder=="") return values.ToArray();
            foreach(string token in TestOrder.Split(',')) {
                int op;
                if(!Int32.TryParse(token,out op) || Array.IndexOf(MainForm.TestProjects,op)<0 || values.Contains(op)) return null;
                values.Add(op);
            }
            return values.ToArray();
        }
        public int[] Order(){return ParseOrder()??new int[0];}
        public StationLimits WithProjects(IEnumerable<int> projects) {
            var copy=(StationLimits)MemberwiseClone();
            copy.TestOrder=String.Join(",",projects);
            return copy;
        }
        public static StationLimits Read(string file) {
            return File.Exists(file)?Parse(File.ReadAllLines(file)):new StationLimits();
        }
        public static StationLimits Parse(IEnumerable<string> lines) {
            var a=new StationLimits();
            bool hasConnectedRssiLimits=false;
            foreach(string line in lines) {
                int n=line.IndexOf('='); if(n<1) continue;
                string k=line.Substring(0,n),v=line.Substring(n+1);
                if(k=="Keys"){a.Keys=v;continue;}
                if(k=="TestOrder"){a.TestOrder=MigrateOrder(v);continue;}
                if(k=="IrK1"){a.IrK1=v.ToUpperInvariant();continue;}
                if(k=="IrK2"){a.IrK2=v.ToUpperInvariant();continue;}
                if(k=="IrTxK1"){a.IrTxK1=v.ToUpperInvariant();continue;}
                if(k=="IrTxK2"){a.IrTxK2=v.ToUpperInvariant();continue;}
                if(k=="Station"){a.Station=v;continue;}
                if(k=="Operator"){a.Operator=v;continue;}
                if(k=="SbcDecoder") {a.SbcDecoder=v;continue;}
                if(k=="Confirmed") {a.Confirmed=v=="1";continue;}
                if(k=="RssiAverageMin") {
                    hasConnectedRssiLimits=true;
                    if(!Int32.TryParse(v,NumberStyles.Integer,CultureInfo.InvariantCulture,out a.RssiAverageMin))a.RssiAverageMin=1;
                    continue;
                }
                if(k=="RssiSamples") {
                    if(!Int32.TryParse(v,NumberStyles.Integer,CultureInfo.InvariantCulture,out a.RssiSamples))a.RssiSamples=0;
                    continue;
                }
                if(k=="RecordingSeconds") {
                    if(!Int32.TryParse(v,NumberStyles.Integer,CultureInfo.InvariantCulture,out a.RecordingSeconds))a.RecordingSeconds=0;
                    continue;
                }
                if(k=="ScanSeconds") {
                    if(!Int32.TryParse(v,NumberStyles.Integer,CultureInfo.InvariantCulture,out a.ScanSeconds))a.ScanSeconds=0;
                    continue;
                }
                double x;
                if(!Double.TryParse(v,NumberStyles.Float,CultureInfo.InvariantCulture,out x) || Double.IsNaN(x) || Double.IsInfinity(x)) continue;
                switch(k) {
                    case "TimeoutSeconds":a.TimeoutSeconds=(int)x;break;case "KeySeconds":a.KeySeconds=(int)x;break;case "BatMin":a.BatMin=(int)x;break; case "BatMax":a.BatMax=(int)x;break;
                    case "AmpMin":a.AmpMin=x;break; case "AmpMax":a.AmpMax=x;break;
                    case "FreqMin":a.FreqMin=x;break; case "FreqMax":a.FreqMax=x;break;
                    case "SnrMin":a.SnrMin=x;break;case "ThdMax":a.ThdMax=x;break;case "LossMax":a.LossMax=x;break;
                }
            }
            if(!hasConnectedRssiLimits) {
                // Full V0.3 profiles get the new tests. Custom subsets retain their selection.
                if(a.Order().Length==8 && Array.IndexOf(a.Order(),MainForm.RssiTest)<0)
                    a.TestOrder=MainForm.ChipIdTest+","+a.TestOrder+","+MainForm.RssiTest;
                a.Confirmed=false;
            }
            int[] order=a.Order();
            if(order!=null && Array.IndexOf(order,MainForm.ChipIdTest)>0) {
                var moved=new List<int>(order);
                moved.Remove(MainForm.ChipIdTest);
                moved.Insert(0,MainForm.ChipIdTest);
                a.TestOrder=String.Join(",",moved);
            }
            return a;
        }
        public bool Valid {get {return InvalidField()==null;}}

        public string InvalidField() {
            if(ParseOrder()==null)return "TestOrder";
            if(KeyMask()==0)return "Keys";
            if(TimeoutSeconds<10 || TimeoutSeconds>120)return "TimeoutSeconds";
            if(RecordingSeconds<10 || RecordingSeconds>120)return "RecordingSeconds";
            if(ScanSeconds<5 || ScanSeconds>120)return "ScanSeconds";
            if(KeySeconds<30 || KeySeconds>300)return "KeySeconds";
            const string infrared=@"^(NEC|RC6),[0-9A-F]{2},[0-9A-F]{2}$";
            if(!Regex.IsMatch(IrK1,infrared))return "IrK1";
            if(!Regex.IsMatch(IrK2,infrared))return "IrK2";
            if(!Regex.IsMatch(IrTxK1,infrared))return "IrTxK1";
            if(!Regex.IsMatch(IrTxK2,infrared))return "IrTxK2";
            if(RssiAverageMin<-127 || RssiAverageMin>0)return "RssiAverageMin";
            if(RssiSamples<1 || RssiSamples>100)return "RssiSamples";
            if(String.IsNullOrWhiteSpace(Station))return "Station";
            if(BatMin<=0)return "BatMin";
            if(BatMax<=BatMin)return "BatMax";
            if(!(FreqMin>0))return "FreqMin";
            if(!(FreqMax>FreqMin && FreqMax<8000))return "FreqMax";
            if(!(AmpMin<AmpMax))return "AmpMin";
            if(!(AmpMax<=0))return "AmpMax";
            if(!(SnrMin>=0))return "SnrMin";
            if(!(ThdMax>=0 && ThdMax<=100))return "ThdMax";
            if(!(LossMax>=0 && LossMax<=100))return "LossMax";
            return null;
        }
        public string[] Lines() {
            return new[]{"Keys="+Keys,"TestOrder="+TestOrder,"IrK1="+IrK1,"IrK2="+IrK2,"IrTxK1="+IrTxK1,"IrTxK2="+IrTxK2,"TimeoutSeconds="+TimeoutSeconds,"KeySeconds="+KeySeconds,"Station="+Station,"Operator="+Operator,"RssiAverageMin="+RssiAverageMin,"RssiSamples="+RssiSamples,"BatMin="+BatMin,"BatMax="+BatMax,"AmpMin="+F(AmpMin),"AmpMax="+F(AmpMax),"FreqMin="+F(FreqMin),"FreqMax="+F(FreqMax),
              "SnrMin="+F(SnrMin),"ThdMax="+F(ThdMax),"LossMax="+F(LossMax),"SbcDecoder="+SbcDecoder,"RecordingSeconds="+RecordingSeconds,"ScanSeconds="+ScanSeconds,"Confirmed="+(Confirmed?"1":"0")};
        }
        public void Save(string file) {
            string temp=file+"."+Guid.NewGuid().ToString("N")+".tmp";
            try {
                File.WriteAllLines(temp,Lines(),new UTF8Encoding(false));
                if(File.Exists(file)) File.Replace(temp,file,null);
                else File.Move(temp,file);
            } finally {File.Delete(temp);}
        }
        static string F(double x) {return x.ToString(CultureInfo.InvariantCulture);}
    }

    internal sealed class VoiceCapture {
        readonly MemoryStream sbc=new MemoryStream();
        public bool Started,Ended;
        public int Received,Lost,Invalid;
        public int RecordedSamples {get {return Received*128;}}
        public int AcceptedBytes {get {return (int)sbc.Length;}}
        uint expectedPacket, expectedTs;
        bool packetSn=true, frameSn=true;
        static uint U32(byte[] p,int n) {return ((uint)p[n]<<24)|((uint)p[n+1]<<16)|((uint)p[n+2]<<8)|p[n+3];}
        public void Feed(byte[] p) {
            if(p.Length==5 && Encoding.ASCII.GetString(p)=="START") {if(!Started) Started=true;return;}
            if(p.Length==8 && Encoding.ASCII.GetString(p)=="AUDIOEND") {Ended=Started;return;}
            if(!Started || Ended || p.Length<76 || (p.Length-8)%68!=0) {Invalid++;return;}
            int frames=(p.Length-8)/68; if(frames>3) {Invalid++;return;}
            uint seq=U32(p,0),ts=U32(p,4);
            uint delta=unchecked(ts-expectedTs);
            uint gap=delta/8;
            // A missing packet accounts for at least one missing audio frame.
            // Older firmware wrote the first frame index into SN.
            bool isPacketSn=packetSn && unchecked(seq-expectedPacket)<=gap;
            bool isFrameSn=frameSn && seq==ts/8;
            if(gap>10000 || delta%8!=0 || (!isPacketSn && !isFrameSn)) {Invalid+=frames;return;}
            packetSn=isPacketSn;frameSn=isFrameSn;
            Lost+=(int)gap;
            for(int i=0;i<frames;i++) {
                int off=8+68*i;
                if(!IsValidFrame(p,off)) {Invalid++;continue;}
                sbc.Write(p,off,68);Received++;
            }
            expectedPacket=unchecked(seq+1);
            expectedTs=unchecked(ts+(uint)frames*8);
        }
        public double Loss {get {return Received+Lost==0?100:100.0*Lost/(Received+Lost);}}
        public byte[] Bytes {get {return sbc.ToArray();}}
        public void FeedWave(LiveWave wave,int start) {
            if(wave!=null && start<AcceptedBytes) wave.Feed(sbc.GetBuffer(),start,AcceptedBytes-start);
        }
        public void Save(string path) {File.WriteAllBytes(path,Bytes);}
        static bool IsValidFrame(byte[] data,int offset) {
            // The fixed mono/eight-subband format covers two header bytes and four scale-factor bytes.
            if(data[offset]!=0x9c || data[offset+1]!=0x31 || data[offset+2]!=0x1e)return false;
            int crc=0x0f;
            for(int i=1;i<8;i++) {
                if(i==3)continue;
                crc^=data[offset+i];
                for(int bit=0;bit<8;bit++) crc=((crc<<1)^((crc&0x80)==0?0:0x1d))&0xff;
            }
            return crc==data[offset+3];
        }
    }

    internal sealed class AudioMetrics {
        public const int SampleRate=16000;
        public const int ToneSeconds=3;
        public double Frequency,Amplitude,Snr,Thd;
        public static string DecoderPath(string exe) {
            string path=Path.IsPathRooted(exe)?exe:Path.Combine(AppDomain.CurrentDomain.BaseDirectory,exe);
            if(!File.Exists(path))throw new FileNotFoundException("Missing VCR SBC decoder",path);
            return path;
        }
        public static MemoryStream Tone() {
            var s=new MemoryStream(); var w=new BinaryWriter(s);
            int n=SampleRate*ToneSeconds;
            w.Write(Encoding.ASCII.GetBytes("RIFF"));w.Write(36+2*n);w.Write(Encoding.ASCII.GetBytes("WAVEfmt "));
            w.Write(16);w.Write((short)1);w.Write((short)1);w.Write(SampleRate);w.Write(2*SampleRate);w.Write((short)2);w.Write((short)16);
            w.Write(Encoding.ASCII.GetBytes("data"));w.Write(n*2);
            for(int i=0;i<n;i++) w.Write((short)(8192*Math.Sin(2*Math.PI*1000*i/SampleRate)));
            w.Flush();s.Position=0;return s;
        }
        public static AudioMetrics Decode(string exe,string sbc,string wav,out double[] waveform) {
            waveform=null;
            waveform=DecodeWaveform(exe,sbc,wav);
            return Analyze(waveform);
        }
        public static double[] DecodeWaveform(string exe,string sbc,string wav) {
            var psi=new ProcessStartInfo(DecoderPath(exe),"--wav \""+sbc+"\" \""+wav+"\"") {UseShellExecute=false,CreateNoWindow=true};
            using(var p=Process.Start(psi)) {
                if(!p.WaitForExit(15000)){p.Kill();throw new IOException("SBC decoder timeout");}
                if(p.ExitCode!=0)throw new IOException("SBC decoder failed");
            }
            byte[] b=File.ReadAllBytes(wav);if(b.Length<44 || Encoding.ASCII.GetString(b,0,4)!="RIFF")throw new IOException("Invalid WAV");
            for(int k=12;k+8<=b.Length;) {
                int len=BitConverter.ToInt32(b,k+4); if(len<0 || (long)k+8+len>b.Length)throw new IOException("Invalid WAV chunk");
                if(Encoding.ASCII.GetString(b,k,4)=="data") {
                    var a=new double[len/2];for(int i=0;i<a.Length;i++)a[i]=BitConverter.ToInt16(b,k+8+2*i)/32768.0;
                    return a;
                }
                k+=8+len+(len&1);
            }
            throw new IOException("No WAV samples");
        }
        static double TonePower(double[] a,double f) {
            double c=0,s=0;
            for(int i=0;i<a.Length;i++){double t=2*Math.PI*f*i/16000;c+=a[i]*Math.Cos(t);s+=a[i]*Math.Sin(t);}
            return 2*(c*c+s*s)/((double)a.Length*a.Length);
        }
        public static AudioMetrics Analyze(double[] raw) {
            // Central 1 s of acoustic recording; estimate fundamental, harmonics, residual.
            if(raw.Length<24000)throw new IOException("Insufficient audio (need 1.5 s)");
            var a=new double[16000];Array.Copy(raw,(raw.Length-a.Length)/2,a,0,a.Length);
            double mean=0;foreach(double v in a)mean+=v;mean/=a.Length;
            double total=0;int clipped=0;
            for(int i=0;i<a.Length;i++){if(Math.Abs(a[i])>=.999)clipped++;a[i]-=mean;total+=a[i]*a[i];}
            total/=a.Length;if(total<1e-10 || clipped>10)throw new IOException("Silence or clipping");
            double peak=0,freq=0;
            for(int f=800;f<=1200;f+=2){double pow=TonePower(a,f);if(pow>peak){peak=pow;freq=f;}}
            double center=freq;for(double f=center-1.5;f<=center+1.5;f+=.25){double pow=TonePower(a,f);if(pow>peak){peak=pow;freq=f;}}
            double harmonics=0;for(int i=2;i<=5;i++)harmonics+=TonePower(a,freq*i);
            return new AudioMetrics{Frequency=freq,Amplitude=10*Math.Log10(total),Snr=10*Math.Log10(peak/Math.Max(1e-12,total-peak-harmonics)),Thd=100*Math.Sqrt(harmonics/Math.Max(1e-12,peak))};
        }
    }

    // Minimal OOXML workbook with explicitly typed text cells, preserving
    // ICCID's complete 18-20 characters and ChipID's 32 hex digits in Excel.
    internal static class XlsxExport {
        static void Part(System.IO.Compression.ZipArchive z,string name,string body) {
            using(var w=new StreamWriter(z.CreateEntry(name).Open(),new UTF8Encoding(false)))w.Write(body);
        }
        public static void Save(string path,IEnumerable<string[]> rows) {
            using(var f=new FileStream(path,FileMode.Create,FileAccess.ReadWrite))
            using(var z=new System.IO.Compression.ZipArchive(f,System.IO.Compression.ZipArchiveMode.Create)) {
                Part(z,"[Content_Types].xml","<?xml version=\"1.0\" encoding=\"UTF-8\"?><Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/xml\"/><Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/><Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/></Types>");
                Part(z,"_rels/.rels","<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/></Relationships>");
                Part(z,"xl/workbook.xml","<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"><sheets><sheet name=\"VCR\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>");
                Part(z,"xl/_rels/workbook.xml.rels","<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet1.xml\"/></Relationships>");
                using(var w=System.Xml.XmlWriter.Create(z.CreateEntry("xl/worksheets/sheet1.xml").Open(),new System.Xml.XmlWriterSettings{Encoding=new UTF8Encoding(false),CloseOutput=true})) {
                    w.WriteStartElement("worksheet","http://schemas.openxmlformats.org/spreadsheetml/2006/main");
                    w.WriteStartElement("cols","http://schemas.openxmlformats.org/spreadsheetml/2006/main");for(int c=1;c<=9;c++){w.WriteStartElement("col","http://schemas.openxmlformats.org/spreadsheetml/2006/main");w.WriteAttributeString("min",c.ToString());w.WriteAttributeString("max",c.ToString());w.WriteAttributeString("width",c==1?"24":c==3?"36":c==2||c==4?"22":c==9?"44":"18");w.WriteAttributeString("customWidth","1");w.WriteEndElement();}w.WriteEndElement();
                    w.WriteStartElement("sheetData","http://schemas.openxmlformats.org/spreadsheetml/2006/main");int rn=0;
                    foreach(string[] row in rows){w.WriteStartElement("row","http://schemas.openxmlformats.org/spreadsheetml/2006/main");w.WriteAttributeString("r",(++rn).ToString());
                        foreach(string value in row){w.WriteStartElement("c","http://schemas.openxmlformats.org/spreadsheetml/2006/main");w.WriteAttributeString("t","inlineStr");w.WriteStartElement("is","http://schemas.openxmlformats.org/spreadsheetml/2006/main");w.WriteStartElement("t","http://schemas.openxmlformats.org/spreadsheetml/2006/main");w.WriteAttributeString("xml","space",null,"preserve");w.WriteString(value??"");w.WriteEndElement();w.WriteEndElement();w.WriteEndElement();}
                        w.WriteEndElement();
                    }
                    w.WriteEndElement();w.WriteEndElement();
                }
            }
        }
        public static string[] ParseCsv(string line) {
            var cells=new List<string>();var b=new StringBuilder();bool q=false;
            for(int i=0;i<line.Length;i++){
                char c=line[i];
                if(c=='"'){if(q && i+1<line.Length && line[i+1]=='"'){b.Append('"');i++;}else q=!q;}
                else if(c==',' && !q){cells.Add(b.ToString());b.Clear();}else b.Append(c);
            }
            cells.Add(b.ToString());return cells.ToArray();
        }
    }

    // The bundled libsbc decoder receives only actual SBC frames; the
    // bounded queue prevents audio display from blocking the serial RX loop.
    internal sealed class LiveWave : IDisposable {
        readonly System.Collections.Concurrent.BlockingCollection<byte[]> queue=new System.Collections.Concurrent.BlockingCollection<byte[]>(64);
        readonly double[] ring=new double[16000];
        readonly object gate=new object();
        readonly Process proc;
        readonly System.Threading.Thread writer,reader;
        int pos,count;volatile bool failed;
        public LiveWave(string exe) {
            var info=new ProcessStartInfo(AudioMetrics.DecoderPath(exe),"--pcm"){
                UseShellExecute=false,CreateNoWindow=true,RedirectStandardInput=true,RedirectStandardOutput=true,RedirectStandardError=true};
            proc=Process.Start(info);proc.ErrorDataReceived+=delegate{};proc.BeginErrorReadLine();
            writer=new System.Threading.Thread(delegate(){
                try {var output=proc.StandardInput.BaseStream;foreach(byte[] b in queue.GetConsumingEnumerable()){output.Write(b,0,b.Length);output.Flush();}proc.StandardInput.Close();}
                catch{failed=true;}
            });writer.IsBackground=true;writer.Start();
            reader=new System.Threading.Thread(delegate(){
                try {var input=proc.StandardOutput.BaseStream;var buffer=new byte[4096];int n,lo=-1;
                    while((n=input.Read(buffer,0,buffer.Length))>0){lock(gate){for(int i=0;i<n;i++){if(lo<0)lo=buffer[i];else{
                        short sample=(short)(lo|(buffer[i]<<8));ring[pos]=sample/32768.0;pos=(pos+1)%ring.Length;if(count<ring.Length)count++;lo=-1;}}}}
                }catch{failed=true;}
            });reader.IsBackground=true;reader.Start();
        }
        public void Feed(byte[] sbc,int offset,int count){
            if(failed)return;
            var frames=new byte[count];
            Buffer.BlockCopy(sbc,offset,frames,0,count);
            if(!queue.TryAdd(frames))failed=true;
        }
        public double[] Snapshot() {lock(gate){var result=new double[count];for(int i=0;i<count;i++)result[i]=ring[(pos-count+i+ring.Length)%ring.Length];return result;}}
        public void Dispose(){
            queue.CompleteAdding();
            if(!proc.WaitForExit(1000))try{proc.Kill();}catch{}
            writer.Join(1000);reader.Join(1000);proc.Dispose();queue.Dispose();
        }
    }
}
