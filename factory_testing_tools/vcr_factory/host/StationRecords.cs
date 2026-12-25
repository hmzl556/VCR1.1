using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Text;
using System.Windows.Forms;

namespace VcrFactory {
    internal sealed partial class MainForm {
        static readonly string[] HistoryColumns={"Time","Station","Operator","MAC","ChipID","ICCID","Version","Overall","Item","State","Result"};
        static readonly string[] ExportColumns={"Time","MAC","ChipID","ICCID","Version","Station","Operator","Overall","FailedItems"};

        static string[] NormalizeHistoryRow(string[] row) {
            if(row.Length==HistoryColumns.Length) return row;
            if(row.Length!=HistoryColumns.Length-1) return null;
            var normalized=new string[HistoryColumns.Length];
            Array.Copy(row,0,normalized,0,4);
            normalized[4]="";
            Array.Copy(row,4,normalized,5,row.Length-4);
            return normalized;
        }

        void SaveVoiceDetails(string basis,DateTimeOffset endedAt,string state,string result,string error,
            string analysisError,AudioMetrics metrics,string sbcFile,string wavFile) {
            var culture=CultureInfo.InvariantCulture;
            var details=new[]{
                "run_id="+runId,
                "station="+DetailValue(limits.Station),
                "operator="+DetailValue(limits.Operator),
                "mode="+activeMode.ToString(culture),
                "mac="+target,
                "chipid="+chipid,
                "iccid="+sim,
                "firmware_version="+version,
                "kind="+(toneTest?"mic_1khz":"recording"),
                "requested_at="+voiceRequestedAt.ToString("O",culture),
                "started_at="+(voiceStartedAt.HasValue?voiceStartedAt.Value.ToString("O",culture):""),
                "ended_at="+endedAt.ToString("O",culture),
                "received_start="+capture.Started,
                "received_audioend="+capture.Ended,
                "tone_completed="+toneCompleted,
                "state="+state,
                "result="+DetailValue(result),
                "error="+DetailValue(error),
                "analysis_error="+DetailValue(analysisError),
                "frames_received="+capture.Received.ToString(culture),
                "frames_missing="+capture.Lost.ToString(culture),
                "frames_invalid="+capture.Invalid.ToString(culture),
                "loss_percent="+(capture.Started?capture.Loss.ToString("R",culture):""),
                "sample_rate_hz="+(capture.Started?AudioMetrics.SampleRate.ToString(culture):""),
                "frequency_hz="+(metrics==null?"":metrics.Frequency.ToString("R",culture)),
                "amplitude_dbfs="+(metrics==null?"":metrics.Amplitude.ToString("R",culture)),
                "snr_db="+(metrics==null?"":metrics.Snr.ToString("R",culture)),
                "thd_percent="+(metrics==null?"":metrics.Thd.ToString("R",culture)),
                "sbc_file="+sbcFile,
                "wav_file="+wavFile,
                "limits_confirmed="+limits.Confirmed,
                "loss_max_percent="+limits.LossMax.ToString("R",culture),
                "frequency_min_hz="+limits.FreqMin.ToString("R",culture),
                "frequency_max_hz="+limits.FreqMax.ToString("R",culture),
                "amplitude_min_dbfs="+limits.AmpMin.ToString("R",culture),
                "amplitude_max_dbfs="+limits.AmpMax.ToString("R",culture),
                "snr_min_db="+limits.SnrMin.ToString("R",culture),
                "thd_max_percent="+limits.ThdMax.ToString("R",culture)
            };
            Directory.CreateDirectory(recordDir);
            using(var file=new FileStream(basis+".txt",FileMode.CreateNew,FileAccess.Write,FileShare.Read))
            using(var output=new StreamWriter(file,new UTF8Encoding(true))) {
                foreach(string line in details)output.WriteLine(line);
            }
        }

        static string DetailValue(string value) {
            return (value??"").Replace("\\","\\\\").Replace("\r","\\r").Replace("\n","\\n");
        }

        void EditStation() {
            string file=StationFileForMode(activeMode);
            using(var dlg=new StationConfigDialog(testMode.Text,limits,updated=>updated.Save(file))) {
                if(ShowFactoryDialog(dlg)!=DialogResult.OK)return;
                limits=dlg.SavedLimits;
                ClearCurrentTests();
                UpdateControls();
            }
        }

        List<string[]> ReadHistory() {
            var data=new List<string[]>();
            string path=Path.Combine(recordDir,"history.csv");
            if(!File.Exists(path)) return data;
            foreach(string line in File.ReadLines(path,Encoding.UTF8)) {
                string[] row=NormalizeHistoryRow(XlsxExport.ParseCsv(line));
                if(row!=null && row[0]!="Time") data.Add(row);
            }
            return data;
        }

        static bool TryGetRunTime(string value,out DateTime time) {
            time=DateTime.MinValue;
            return value!=null && value.Length>=19 && DateTime.TryParseExact(value.Substring(0,19),"yyyyMMdd_HHmmss_fff",
                CultureInfo.InvariantCulture,DateTimeStyles.None,out time);
        }

        static string FormatRunTime(string value) {
            DateTime time;
            return TryGetRunTime(value,out time)
                ?time.ToString("yyyy-MM-dd HH:mm:ss.fff",CultureInfo.InvariantCulture):value;
        }

        static bool TryGetHistoryBounds(IEnumerable<string[]> rows,out DateTime earliest,out DateTime latest) {
            earliest=DateTime.MaxValue;latest=DateTime.MinValue;
            foreach(var row in rows) {
                DateTime stamp;
                if(!TryGetRunTime(row[0],out stamp))continue;
                if(stamp<earliest)earliest=stamp;
                if(stamp>latest)latest=stamp;
            }
            return earliest!=DateTime.MaxValue;
        }

        static DateTimePicker CreateRunTimePicker(DateTime value,int width) {
            return new DateTimePicker {Width=width,Format=DateTimePickerFormat.Custom,CustomFormat="yyyy-MM-dd HH:mm:ss",
                ShowUpDown=true,Value=new DateTime(value.Year,value.Month,value.Day,value.Hour,value.Minute,value.Second)};
        }

        static List<string[]> FilterHistoryByRange(IEnumerable<string[]> rows,DateTime from,DateTime toSecond) {
            var selected=new List<string[]>();
            foreach(var row in rows) if(MatchesHistory(row,from,toSecond,"","","","","全部")) selected.Add(row);
            return selected;
        }

        static string NonPassItems(IEnumerable<string[]> runRows) {
            var names=new List<string>();
            var seen=new HashSet<string>(StringComparer.Ordinal);
            foreach(string[] row in runRows) {
                string item=row[8].Trim(), state=row[9].Trim();
                if(item.Length==0 || state=="PASS" || state==VersionReadState)continue;
                if(seen.Add(item))names.Add(item+" ("+state+")");
            }
            return String.Join("、",names.ToArray());
        }

        // 原始 history.csv 保留每轮每项的明细；导出表格按设备 MAC 取最新一轮汇总，非 PASS 时附上该轮未通过项目。
        static IEnumerable<string[]> WithExportHeader(IEnumerable<string[]> rawRows) {
            yield return ExportColumns;
            var latestByDevice=new Dictionary<string,List<string[]>>(StringComparer.OrdinalIgnoreCase);
            var latestRun=new Dictionary<string,string>(StringComparer.OrdinalIgnoreCase);
            foreach(var source in rawRows) {
                string[] row=NormalizeHistoryRow(source);
                if(row==null)continue;
                string device=row[3].Trim();
                if(device.Length==0)device=row[0];
                string existingRun;
                if(!latestRun.TryGetValue(device,out existingRun) || String.CompareOrdinal(row[0],existingRun)>0) {
                    latestRun[device]=row[0];
                    latestByDevice[device]=new List<string[]>{row};
                } else if(row[0]==existingRun) latestByDevice[device].Add(row);
            }
            var devices=new List<string>(latestByDevice.Keys);
            devices.Sort(delegate(string left,string right){return String.CompareOrdinal(latestRun[left],latestRun[right]);});
            foreach(string device in devices) {
                List<string[]> runRows=latestByDevice[device];
                string[] row=runRows[0];
                DateTime stamp;
                string time=TryGetRunTime(row[0],out stamp)
                    ?stamp.ToString("yyyyMMdd_HHmmss",CultureInfo.InvariantCulture):row[0];
                string failed=row[7]=="PASS"?"":NonPassItems(runRows);
                yield return new[]{time,row[3],row[4],row[5],row[6],row[1],row[2],row[7],failed};
            }
        }

        static bool ContainsText(string value,string query) {
            return value.IndexOf(query.Trim(),StringComparison.OrdinalIgnoreCase)>=0;
        }

        static bool MatchesHistory(string[] raw,DateTime from,DateTime toSecond,string mac,string chipid,string iccid,string version,string overall) {
            string[] row=NormalizeHistoryRow(raw);
            if(row==null)return false;
            DateTime recordTime;
            if(!TryGetRunTime(row[0],out recordTime) || recordTime<from || recordTime>=toSecond.AddSeconds(1))return false;
            return ContainsText(row[3].Replace(":","").Replace("-",""),mac.Replace(":","").Replace("-",""))
                && ContainsText(row[4],chipid)
                && ContainsText(row[5],iccid) && ContainsText(row[6],version)
                && (overall=="全部" || row[7]==overall);
        }

        void History() {
            List<string[]> all;
            try {all=ReadHistory();}
            catch(Exception ex){MessageBox.Show(this,"历史记录读取失败："+ex.Message);return;}
            using(var dlg=new Form {Text="历史记录",Width=1360,Height=660,StartPosition=FormStartPosition.CenterParent}) {
                var filters=new FlowLayoutPanel {Dock=DockStyle.Top,Height=104,Padding=new Padding(6)};
                DateTime earliest,latest;
                if(!TryGetHistoryBounds(all,out earliest,out latest)) {earliest=DateTime.Today;latest=DateTime.Now;}
                var fromTime=CreateRunTimePicker(earliest,158);
                var toTime=CreateRunTimePicker(latest,158);
                filters.Controls.Add(new Label {Text="开始时间",AutoSize=true,Margin=new Padding(6,8,0,0)});
                filters.Controls.Add(fromTime);
                filters.Controls.Add(new Label {Text="结束时间",AutoSize=true,Margin=new Padding(6,8,0,0)});
                filters.Controls.Add(toTime);
                var mac=AddFilter(filters,"MAC",120);
                var chipid=AddFilter(filters,"ChipID",190);
                var iccid=AddFilter(filters,"ICCID",150);
                var version=AddFilter(filters,"版本",85);
                var result=new ComboBox {Width=105,DropDownStyle=ComboBoxStyle.DropDownList};
                result.Items.AddRange(new[]{"全部","PASS","FAIL","DEBUG","PARTIAL"});
                result.SelectedIndex=0;
                filters.Controls.Add(new Label {Text="整机结果",AutoSize=true,Margin=new Padding(6,8,0,0)});
                filters.Controls.Add(result);
                var table=new ListView {HideSelection=false,ShowItemToolTips=true};
                SetupList(table,new[]{"时间","工位","操作员","MAC","ChipID","ICCID","版本","整机结果","检测项目","状态","实测结果"},
                    new[]{180,76,80,118,270,175,130,90,158,76,395});
                var visible=new List<string[]>();
                var exportTable=new Button {Text="导出查询结果 (.xlsx)",Dock=DockStyle.Bottom,Height=40};
                Action update=delegate {
                    table.BeginUpdate();
                    table.Items.Clear();
                    visible.Clear();
                    bool validRange=fromTime.Value<=toTime.Value;
                    if(validRange) foreach(var row in all) {
                        if(!MatchesHistory(row,fromTime.Value,toTime.Value,mac.Text,chipid.Text,iccid.Text,version.Text,result.Text))continue;
                        visible.Add(row);
                        var display=(string[])row.Clone();
                        display[0]=FormatRunTime(row[0]);
                        table.Items.Add(new ListViewItem(display) {ToolTipText=row[10]});
                    }
                    exportTable.Enabled=validRange;
                    table.EndUpdate();
                };
                fromTime.ValueChanged+=delegate {update();};
                toTime.ValueChanged+=delegate {update();};
                foreach(var filter in new[]{mac,chipid,iccid,version}) filter.TextChanged+=delegate {update();};
                result.SelectedIndexChanged+=delegate {update();};
                exportTable.Click+=delegate {
                    string range=fromTime.Value.ToString("yyyyMMdd_HHmmss",CultureInfo.InvariantCulture)+"_"+
                        toTime.Value.ToString("yyyyMMdd_HHmmss",CultureInfo.InvariantCulture);
                    using(var picker=new SaveFileDialog {Filter="Excel (*.xlsx)|*.xlsx",FileName="VCR_history_"+range+".xlsx"}) {
                        if(picker.ShowDialog(dlg)!=DialogResult.OK)return;
                        try {XlsxExport.Save(picker.FileName,WithExportHeader(visible));}
                        catch(Exception ex){MessageBox.Show(dlg,ex.Message);}
                    }
                };
                dlg.Controls.Add(table);dlg.Controls.Add(filters);dlg.Controls.Add(exportTable);
                update();
                ShowFactoryDialog(dlg);
            }
        }

        bool PromptExportRange(List<string[]> history,out DateTime fromTime,out DateTime toTime) {
            DateTime earliest,latest;
            if(!TryGetHistoryBounds(history,out earliest,out latest)) {earliest=DateTime.Today;latest=DateTime.Now;}
            fromTime=toTime=DateTime.MinValue;
            using(var dlg=new Form {Text="选择导出时间范围",Width=400,Height=230,
                FormBorderStyle=FormBorderStyle.FixedDialog,StartPosition=FormStartPosition.CenterParent,
                MaximizeBox=false,MinimizeBox=false,ShowInTaskbar=false}) {
                var startLabel=new Label {Text="开始时间",AutoSize=true,Location=new Point(24,24)};
                var endLabel=new Label {Text="结束时间",AutoSize=true,Location=new Point(24,68)};
                var fromPicker=CreateRunTimePicker(earliest,210);fromPicker.Location=new Point(118,20);
                var toPicker=CreateRunTimePicker(latest,210);toPicker.Location=new Point(118,64);
                var hint=new Label {Text="范围为闭区间，包含起止秒；下一步选择保存位置。",AutoSize=true,Location=new Point(24,101)};
                var invalid=new Label {AutoSize=true,Location=new Point(24,124),ForeColor=Color.Firebrick};
                var ok=new Button {Text="下一步：保存",Width=116,Height=32,Location=new Point(156,148),DialogResult=DialogResult.OK};
                var cancel=new Button {Text="取消",Width=80,Height=32,Location=new Point(280,148),DialogResult=DialogResult.Cancel};
                Action refresh=delegate {
                    bool valid=fromPicker.Value<=toPicker.Value;
                    ok.Enabled=valid;
                    invalid.Text=valid?"":"开始时间不能晚于结束时间。";
                };
                fromPicker.ValueChanged+=delegate {refresh();};
                toPicker.ValueChanged+=delegate {refresh();};
                dlg.AcceptButton=ok;dlg.CancelButton=cancel;
                dlg.Controls.AddRange(new Control[]{startLabel,endLabel,fromPicker,toPicker,hint,invalid,ok,cancel});
                refresh();
                if(ShowFactoryDialog(dlg)!=DialogResult.OK)return false;
                fromTime=fromPicker.Value;toTime=toPicker.Value;
                return true;
            }
        }

        internal bool TestChipIdHistory() {
            target="112233AABBCC";handle=0;gattReady=armed=true;
            limits=StationLimits.Parse(new[]{"TestOrder=13","Confirmed=1","TimeoutSeconds=20"});
            limits.Confirmed=true;
            Directory.CreateDirectory(recordDir);
            string path=Path.Combine(recordDir,"history.csv");
            var legacyRow=new[]{"20261219_172008_082_112233AABBCC","1","1","112233AABBCC","89860412345678901234",
                "03070000","PASS","SIM ICCID","PASS","89860412345678901234"};
            File.WriteAllLines(path,new[]{String.Join(",",new[]{"Time","Station","Operator","MAC","ICCID","Version","Overall","Item","State","Result"}),
                String.Join(",",Array.ConvertAll(legacyRow,Quote))},new UTF8Encoding(true));
            BeginRun(limits.Order());
            StartManualTest(ChipIdTest);
            var reply=new List<byte>(new byte[]{0xF7,0x56,0x46,ChipIdTest});
            reply.AddRange(new byte[]{0x00,0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xAA,0xBB,0xCC,0xDD,0xEE,0xFF});
            OnPacket(0,reply.ToArray());
            if(step!=0 || chipid!="00112233445566778899AABBCCDDEEFF" || OverallResult()!="PASS")return false;
            FinishFactory();
            string[] lines=File.ReadAllLines(path,Encoding.UTF8);
            if(lines.Length!=3 || lines[0]!=String.Join(",",HistoryColumns))return false;
            var historyRows=ReadHistory();
            if(historyRows.Count!=2 || historyRows[0][4]!="" || historyRows[0][5]!="89860412345678901234" ||
                historyRows[1][4]!=chipid || historyRows[1][7]!="PASS" || historyRows[1][8]!=TestName(ChipIdTest) || historyRows[1][10]!=chipid)return false;
            return MatchesHistory(historyRows[0],new DateTime(2026,12,19,17,20,0),new DateTime(2026,12,19,17,20,8),"","","78901234","0307","PASS") &&
                !MatchesHistory(historyRows[0],new DateTime(2026,12,19,17,20,9),new DateTime(2026,12,19,18,0,0),"","","78901234","0307","PASS") &&
                MatchesHistory(historyRows[1],DateTime.Now.AddMinutes(-1),DateTime.Now.AddMinutes(1),"","00112233","","","PASS");
        }

        internal bool TestSummaryExport() {
            string[] expectedHeader={"Time","MAC","ChipID","ICCID","Version","Station","Operator","Overall","FailedItems"};
            var firstFail=new[]{"20261223_214000_000_36330C00860E","1","1","36330C00860E","4150345A3236","898604E1152640006498",
                "03080000","FAIL","MIC 1 kHz 测试","FAIL","detail-a"};
            var oldDevice=new[]{"20261223_210000_000_AABBCCDDEEFF","2","3","AABBCCDDEEFF","ChipB","ICCID-B",
                "03070000","PASS","29 键","PASS","detail-b"};
            var latestPass=new[]{"20261223_215635_909_36330C00860E","1","1","36330C00860E","4150345A3236","898604E1152640006498",
                "03080000","PASS","29 键","PASS","detail-c"};
            var sameRunSecondItem=(string[])latestPass.Clone();
            sameRunSecondItem[8]="电池电压 (mV)";
            var legacy=new[]{"20261223_220000_001_112233445566","4","5","112233445566","89860400000000001234","03080000","PASS","SIM ICCID","PASS","detail-d"};
            var partialVersion=new[]{"20261223_221805_250_445566778899","6","7","445566778899","A1B2C3","ICCID-P",
                "03080000","PARTIAL","固件版本",VersionReadState,"03080000"};
            var partialMic=(string[])partialVersion.Clone();
            partialMic[8]="MIC 1 kHz 测试";partialMic[9]="FAIL";partialMic[10]="频率偏低";
            var partialKeys=(string[])partialVersion.Clone();
            partialKeys[8]="29 键";partialKeys[9]="未完成";partialKeys[10]="手动取消";
            var partialRssi=(string[])partialVersion.Clone();
            partialRssi[8]="BLE RSSI 射频强度";partialRssi[9]="未测试";partialRssi[10]="";
            var rows=new List<string[]>();
            foreach(var row in WithExportHeader(new[]{latestPass,partialMic,firstFail,oldDevice,partialKeys,sameRunSecondItem,partialVersion,partialRssi,legacy}))rows.Add(row);
            if(rows.Count!=5 || rows[0].Length!=expectedHeader.Length)return false;
            for(int i=0;i<expectedHeader.Length;i++)if(rows[0][i]!=expectedHeader[i])return false;
            if(rows[1][0]!="20261223_210000" || rows[1][1]!="AABBCCDDEEFF" || rows[1][2]!="ChipB" ||
                rows[1][3]!="ICCID-B" || rows[1][4]!="03070000" || rows[1][5]!="2" ||
                rows[1][6]!="3" || rows[1][7]!="PASS" || rows[1][8]!="")return false;
            if(rows[2][0]!="20261223_215635" || rows[2][1]!="36330C00860E" || rows[2][3]!="898604E1152640006498" ||
                rows[2][7]!="PASS" || rows[2][8]!="")return false;
            if(rows[3][0]!="20261223_220000" || rows[3][1]!="112233445566" || rows[3][2]!="" ||
                rows[3][3]!="89860400000000001234" || rows[3][7]!="PASS" || rows[3][8]!="")return false;
            return rows[4][0]=="20261223_221805" && rows[4][1]=="445566778899" && rows[4][2]=="A1B2C3" &&
                rows[4][3]=="ICCID-P" && rows[4][4]=="03080000" && rows[4][5]=="6" && rows[4][6]=="7" &&
                rows[4][7]=="PARTIAL" &&
                rows[4][8]=="MIC 1 kHz 测试 (FAIL)、29 键 (未完成)、BLE RSSI 射频强度 (未测试)" &&
                rows[4].Length==ExportColumns.Length;
        }

        internal bool TestExportRange() {
            var early=new[]{"20261223_210000_000_AABBCCDDEEFF","1","1","AABBCCDDEEFF","","","0308","PASS","MIC","PASS","ok"};
            var boundary=new[]{"20261223_221805_250_445566778899","1","1","445566778899","","","0308","PARTIAL","MIC","FAIL","bad"};
            var late=new[]{"20261223_221806_001_112233445566","1","1","112233445566","","","0308","PASS","MIC","PASS","ok"};
            var rows=new[]{early,boundary,late};
            DateTime first,last;
            if(!TryGetHistoryBounds(rows,out first,out last) ||
                first!=new DateTime(2026,12,23,21,0,0) || last!=new DateTime(2026,12,23,22,18,6,1))return false;
            var selected=FilterHistoryByRange(rows,new DateTime(2026,12,23,22,18,5),new DateTime(2026,12,23,22,18,5));
            if(selected.Count!=1 || !Object.ReferenceEquals(selected[0],boundary))return false;
            selected=FilterHistoryByRange(rows,new DateTime(2026,12,23,22,18,6),new DateTime(2026,12,23,22,18,6));
            if(selected.Count!=1 || !Object.ReferenceEquals(selected[0],late))return false;
            selected=FilterHistoryByRange(rows,new DateTime(2026,12,23,21,0,0),new DateTime(2026,12,23,22,18,5));
            if(selected.Count!=2 || !Object.ReferenceEquals(selected[0],early) || !Object.ReferenceEquals(selected[1],boundary))return false;
            return FilterHistoryByRange(rows,new DateTime(2026,12,23,22,18,6),new DateTime(2026,12,23,22,18,5)).Count==0;
        }

        static TextBox AddFilter(FlowLayoutPanel bar,string label,int width) {
            bar.Controls.Add(new Label {Text=label,AutoSize=true,Margin=new Padding(6,8,0,0)});
            var field=new TextBox {Width=width,AccessibleName=label};
            bar.Controls.Add(field);
            return field;
        }
    }
}
