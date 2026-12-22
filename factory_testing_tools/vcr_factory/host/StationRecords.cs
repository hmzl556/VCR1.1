using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Text;
using System.Windows.Forms;

namespace VcrFactory {
    internal sealed partial class MainForm {
        static readonly string[] HistoryColumns={"Time","Station","Operator","MAC","ICCID","Version","Overall","Item","State","Result"};

        void EditStation() {
            using(var editorFont=new Font("Consolas",12))
            using(var dlg=new Form {Text="工位配置 · "+testMode.Text+"（阈值需用良品标定）",
                Width=610,Height=560,StartPosition=FormStartPosition.CenterParent}) {
                var editor=new TextBox {Dock=DockStyle.Fill,Multiline=true,ScrollBars=ScrollBars.Vertical,Font=editorFont};
                var lines=new List<string>(limits.Lines());
                lines.RemoveAll(line=>line.StartsWith("TestOrder=") || line.StartsWith("Confirmed="));
                editor.Lines=lines.ToArray();
                var desc=new Label {Dock=DockStyle.Top, Height=54,
                    Text="RssiSamples 为采样数量，RssiAverageMin 为平均 RSSI 下限 (dBm)。\r\n"+
                    "RecordingSeconds 为录音时长（10～120 秒，默认 120 秒）。\r\n"+
                    "勾选确认工位前，请用良品和固定工装标定阈值。"};
                var confirmed=new CheckBox {Text="已用良品和固定工装确认阈值",Dock=DockStyle.Bottom,Height=28,Checked=limits.Confirmed};
                editor.TextChanged+=delegate {confirmed.Checked=false;};
                var save=new Button {Text="保存工位配置",Dock=DockStyle.Bottom,Height=40};
                save.Click+=delegate {
                    try {
                        StationLimits updated=StationLimits.Parse(editor.Lines).WithProjects(limits.Order());
                        if(!updated.Valid) {MessageBox.Show(dlg,"阈值范围无效，请检查。");return;}
                        updated.Confirmed=confirmed.Checked;
                        updated.Save(StationFileForMode(activeMode));
                        limits=updated;
                        ClearCurrentTests();
                        UpdateControls();
                        dlg.DialogResult=DialogResult.OK;
                    } catch(Exception ex) {MessageBox.Show(dlg,ex.Message);}
                };
                dlg.Controls.Add(editor);dlg.Controls.Add(confirmed);dlg.Controls.Add(save);dlg.Controls.Add(desc);
                ShowFactoryDialog(dlg);
            }
        }

        List<string[]> ReadHistory() {
            var data=new List<string[]>();
            string path=Path.Combine(recordDir,"history.csv");
            if(!File.Exists(path)) return data;
            foreach(string line in File.ReadLines(path,Encoding.UTF8)) {
                string[] row=XlsxExport.ParseCsv(line);
                if(row.Length==HistoryColumns.Length && row[0]!="Time") data.Add(row);
            }
            return data;
        }

        static string FormatRunTime(string value) {
            DateTime time;
            return value.Length>=19 && DateTime.TryParseExact(value.Substring(0,19),"yyyyMMdd_HHmmss_fff",
                CultureInfo.InvariantCulture,DateTimeStyles.None,out time)
                ?time.ToString("yyyy-MM-dd HH:mm:ss.fff",CultureInfo.InvariantCulture):value;
        }

        static IEnumerable<string[]> WithHistoryHeader(IEnumerable<string[]> rows) {
            yield return HistoryColumns;
            foreach(var row in rows) yield return row;
        }

        static bool ContainsText(string value,string query) {
            return value.IndexOf(query.Trim(),StringComparison.OrdinalIgnoreCase)>=0;
        }

        static bool MatchesHistory(string[] row,string time,string mac,string iccid,string version,string overall) {
            string rawTime=row[0].Length>19 && row[0][19]=='_'?row[0].Substring(0,19):row[0];
            return (ContainsText(FormatRunTime(row[0]),time) || ContainsText(rawTime,time))
                && ContainsText(row[3].Replace(":","").Replace("-",""),mac.Replace(":","").Replace("-",""))
                && ContainsText(row[4],iccid) && ContainsText(row[5],version)
                && (overall=="全部" || row[6]==overall);
        }

        void History() {
            List<string[]> all;
            try {all=ReadHistory();}
            catch(Exception ex){MessageBox.Show(this,"历史记录读取失败："+ex.Message);return;}
            using(var dlg=new Form {Text="历史记录",Width=1190,Height=620,StartPosition=FormStartPosition.CenterParent}) {
                var filters=new FlowLayoutPanel {Dock=DockStyle.Top,Height=68,Padding=new Padding(6)};
                var time=AddFilter(filters,"时间",170);
                var mac=AddFilter(filters,"MAC",120);
                var iccid=AddFilter(filters,"ICCID",150);
                var version=AddFilter(filters,"版本",85);
                var result=new ComboBox {Width=105,DropDownStyle=ComboBoxStyle.DropDownList};
                result.Items.AddRange(new[]{"全部","PASS","FAIL","DEBUG","PARTIAL"});
                result.SelectedIndex=0;
                filters.Controls.Add(new Label {Text="整机结果",AutoSize=true,Margin=new Padding(6,8,0,0)});
                filters.Controls.Add(result);
                var table=new ListView {HideSelection=false,ShowItemToolTips=true};
                SetupList(table,new[]{"时间","工位","操作员","MAC","ICCID","版本","整机结果","检测项目","状态","实测结果"},
                    new[]{180,76,80,118,175,130,90,158,76,395});
                var visible=new List<string[]>();
                Action update=delegate {
                    table.BeginUpdate();
                    table.Items.Clear();
                    visible.Clear();
                    foreach(var row in all) {
                        if(!MatchesHistory(row,time.Text,mac.Text,iccid.Text,version.Text,result.Text))continue;
                        visible.Add(row);
                        var display=(string[])row.Clone();
                        display[0]=FormatRunTime(row[0]);
                        table.Items.Add(new ListViewItem(display) {ToolTipText=row[9]});
                    }
                    table.EndUpdate();
                };
                foreach(var filter in new[]{time,mac,iccid,version}) filter.TextChanged+=delegate {update();};
                result.SelectedIndexChanged+=delegate {update();};
                var exportTable=new Button {Text="导出查询结果 (.xlsx)",Dock=DockStyle.Bottom,Height=40};
                exportTable.Click+=delegate {
                    using(var picker=new SaveFileDialog {Filter="Excel (*.xlsx)|*.xlsx",FileName="VCR_history.xlsx"}) {
                        if(picker.ShowDialog(dlg)!=DialogResult.OK)return;
                        try {XlsxExport.Save(picker.FileName,WithHistoryHeader(visible));}
                        catch(Exception ex){MessageBox.Show(dlg,ex.Message);}
                    }
                };
                dlg.Controls.Add(table);dlg.Controls.Add(filters);dlg.Controls.Add(exportTable);
                update();
                ShowFactoryDialog(dlg);
            }
        }

        static TextBox AddFilter(FlowLayoutPanel bar,string label,int width) {
            bar.Controls.Add(new Label {Text=label,AutoSize=true,Margin=new Padding(6,8,0,0)});
            var field=new TextBox {Width=width,AccessibleName=label};
            bar.Controls.Add(field);
            return field;
        }
    }
}
