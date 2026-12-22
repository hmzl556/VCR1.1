using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Text.RegularExpressions;

namespace VcrFactory {
    internal sealed partial class MainForm {
        readonly List<int> rssiValues=new List<int>();
        DateTime rssiNext,rssiDeadline;
        bool rssiWaiting,rssiAck,rssiNeedsReconnect;
        int? rssiValue;

        void BeginRssi() {
            rssiValues.Clear();
            rssiWaiting=false;
            rssiNext=DateTime.UtcNow;
            Set(RssiTest,"测试中","等待读取已连接遥控器 RSSI");
        }

        void PollRssi(DateTime now) {
            if(rssiWaiting) {
                if(now>rssiDeadline && pending=="") {
                    // GRSSI replies carry a handle but no request ID. Drain by
                    // reconnecting before another RSSI series after a timeout.
                    rssiNeedsReconnect=true;
                    EndRssi("未完成","等待 RSSI 超时，请重新连接后复测");
                }
                return;
            }
            if(pending!="" || now<rssiNext)return;
            // The shipping AT parser accepts a four-digit 000n handle.
            if(handle>9) {
                EndRssi("未完成","现有 Dongle GRSSI 接口仅支持连接句柄 0000–0009");
                return;
            }
            ExpectRssi(now);
            Send("AT+GRSSI="+handle.ToString("D4",CultureInfo.InvariantCulture));
        }

        void ExpectRssi(DateTime now) {
            rssiWaiting=true;
            rssiAck=false;
            rssiValue=null;
            rssiDeadline=now.AddSeconds(3);
        }

        void AckRssi(bool ok) {
            if(!rssiWaiting)return;
            if(!ok) {EndRssi("未完成","Dongle 拒绝 GRSSI 请求");return;}
            rssiAck=true;
            AcceptRssi();
        }

        void ReadRssi(string line) {
            if(!rssiWaiting || rssiValue.HasValue)return;
            Match match=Regex.Match(line,@"^\+GRSSI:([0-9]{4}),(-?[0-9]{1,3})$");
            if(!match.Success || Int32.Parse(match.Groups[1].Value,CultureInfo.InvariantCulture)!=handle)return;
            int value=Int32.Parse(match.Groups[2].Value,CultureInfo.InvariantCulture);
            if(value< -127 || value>20)return;
            rssiValue=value;
            AcceptRssi();
        }

        void AcceptRssi() {
            if(!rssiAck || !rssiValue.HasValue)return;
            rssiWaiting=false;
            rssiValues.Add(rssiValue.Value);
            if(rssiValues.Count==limits.RssiSamples) {
                bool meetsLimit=rssiValues.Average()>=limits.RssiAverageMin;
                string reference=limits.Confirmed?"":meetsLimit?"参考合格":"参考不合格";
                EndRssi(limits.Confirmed?(meetsLimit?"PASS":"FAIL"):"已测",
                    reference);
            } else {
                Set(RssiTest,"测试中",RssiSummary());
                rssiNext=DateTime.UtcNow.AddMilliseconds(200);
            }
        }

        string RssiSummary() {
            if(rssiValues.Count==0)return "0/"+limits.RssiSamples;
            return String.Format(CultureInfo.InvariantCulture,"{0}/{1} 次；平均 {2:F1}，最大 {3}，最小 {4} dBm",
                rssiValues.Count,limits.RssiSamples,rssiValues.Average(),rssiValues.Max(),rssiValues.Min());
        }

        void EndRssi(string state,string reason) {
            rssiWaiting=false;
            string result=RssiSummary();
            if(reason!="")result+="；"+reason;
            Set(RssiTest,state,result);
            CompleteStep("BLE RSSI "+state+"；"+result);
        }
    }
}
