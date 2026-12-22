using System;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;

namespace VcrFactory {
    // The decoded recording is signed 16-bit mono PCM. WaveOut reports the
    // device's playback position, including when playback starts after a seek.
    internal sealed class WavePlayback {
        const uint TimeMilliseconds=1, TimeSamples=2, TimeBytes=4;
        const int HeaderDone=1;
        static readonly uint HeaderSize=(uint)Marshal.SizeOf(typeof(WaveHeader));
        static readonly int FlagsOffset=Marshal.OffsetOf(typeof(WaveHeader),"Flags").ToInt32();
        IntPtr device, header;
        GCHandle buffer;
        bool prepared;
        int firstSample, sampleCount;

        public void Play(double[] recording,int start) {
            Stop();
            if(recording==null || start<0 || start>=recording.Length)
                throw new ArgumentException("无可回放的录音");

            firstSample=start;
            sampleCount=recording.Length-start;
            var samples=new short[sampleCount];
            for(int i=0;i<samples.Length;i++)samples[i]=(short)(recording[start+i]*32768.0);
            uint rate=AudioMetrics.SampleRate;
            var format=new WaveFormat {
                FormatTag=1,Channels=1,SamplesPerSecond=rate,BytesPerSecond=rate*2,
                BlockAlignment=2,BitsPerSample=16
            };
            IntPtr opened;
            Check(waveOutOpen(out opened,UInt32.MaxValue,ref format,IntPtr.Zero,IntPtr.Zero,0));
            device=opened;
            try {
                buffer=GCHandle.Alloc(samples,GCHandleType.Pinned);
                header=Marshal.AllocHGlobal((int)HeaderSize);
                var packet=new WaveHeader {Data=buffer.AddrOfPinnedObject(),Length=(uint)samples.Length*2};
                Marshal.StructureToPtr(packet,header,false);
                Check(waveOutPrepareHeader(device,header,HeaderSize));
                prepared=true;
                Check(waveOutWrite(device,header,HeaderSize));
            } catch {
                Stop();
                throw;
            }
        }

        public bool ReadPosition(out int sample) {
            if((Marshal.ReadInt32(header,FlagsOffset)&HeaderDone)!=0) {
                sample=firstSample+sampleCount;
                return false;
            }
            var time=new MultimediaTime {Format=TimeSamples};
            Check(waveOutGetPosition(device,ref time,(uint)Marshal.SizeOf(typeof(MultimediaTime))));
            long offset=time.Value;
            switch(time.Format) {
                case TimeMilliseconds: offset=offset*AudioMetrics.SampleRate/1000; break;
                case TimeBytes: offset/=2; break;
                case TimeSamples: break;
                default: throw new IOException("播放设备未返回可用的位置");
            }
            sample=firstSample+(int)Math.Min(offset,sampleCount);
            return true;
        }

        public void Stop() {
            if(device!=IntPtr.Zero) {
                Check(waveOutReset(device));
                if(prepared) {
                    Check(waveOutUnprepareHeader(device,header,HeaderSize));
                    prepared=false;
                }
                Check(waveOutClose(device));
                device=IntPtr.Zero;
            }
            if(header!=IntPtr.Zero) {
                Marshal.FreeHGlobal(header);
                header=IntPtr.Zero;
            }
            if(buffer.IsAllocated)buffer.Free();
        }

        static void Check(uint code) {
            if(code!=0)throw new IOException("Windows 音频设备错误 "+code.ToString(CultureInfo.InvariantCulture));
        }

        [StructLayout(LayoutKind.Sequential,Pack=2)]
        struct WaveFormat {
            public ushort FormatTag, Channels;
            public uint SamplesPerSecond, BytesPerSecond;
            public ushort BlockAlignment, BitsPerSample, ExtraSize;
        }

        [StructLayout(LayoutKind.Sequential)]
        struct WaveHeader {
            public IntPtr Data;
            public uint Length, BytesRecorded;
            public UIntPtr User;
            public uint Flags, Loops;
            public IntPtr Next;
            public UIntPtr Reserved;
        }

        [StructLayout(LayoutKind.Explicit,Size=12)]
        struct MultimediaTime {
            [FieldOffset(0)] public uint Format;
            [FieldOffset(4)] public uint Value;
        }

        [DllImport("winmm.dll")]
        static extern uint waveOutOpen(out IntPtr device,uint deviceId,ref WaveFormat format,IntPtr callback,IntPtr instance,uint flags);
        [DllImport("winmm.dll")]
        static extern uint waveOutPrepareHeader(IntPtr device,IntPtr header,uint size);
        [DllImport("winmm.dll")]
        static extern uint waveOutWrite(IntPtr device,IntPtr header,uint size);
        [DllImport("winmm.dll")]
        static extern uint waveOutGetPosition(IntPtr device,ref MultimediaTime time,uint size);
        [DllImport("winmm.dll")]
        static extern uint waveOutReset(IntPtr device);
        [DllImport("winmm.dll")]
        static extern uint waveOutUnprepareHeader(IntPtr device,IntPtr header,uint size);
        [DllImport("winmm.dll")]
        static extern uint waveOutClose(IntPtr device);
    }
}
