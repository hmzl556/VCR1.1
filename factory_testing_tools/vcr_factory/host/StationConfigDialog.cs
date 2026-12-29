using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Windows.Forms;

namespace VcrFactory {
    internal sealed class StationConfigDialog : Form {
        readonly TabControl tabs=new TabControl {Dock=DockStyle.Fill};
        readonly Label error=new Label {AutoSize=true,ForeColor=Color.Firebrick,Margin=new Padding(3,8,3,4)};
        readonly CheckBox confirmed=new CheckBox {AutoSize=true,Text="已用良品和固定工装确认阈值"};
        readonly Dictionary<string,string> values=new Dictionary<string,string>(StringComparer.Ordinal);
        readonly Dictionary<string,Control> inputs=new Dictionary<string,Control>(StringComparer.Ordinal);
        readonly List<Func<List<string>,bool>> readFields=new List<Func<List<string>,bool>>();
        readonly CheckBox[] keys=new CheckBox[29];
        readonly Label keyCount=new Label {AutoSize=true,Margin=new Padding(8,7,0,0)};
        readonly Font uiFont=new Font("Microsoft YaHei UI",10);
        public StationLimits SavedLimits {get; private set;}

        public StationConfigDialog(string mode,StationLimits current,Action<StationLimits> save) {
            Text="工位配置 · "+mode;
            Font=uiFont;
            ClientSize=new Size(580,465);
            MinimumSize=new Size(540,440);
            StartPosition=FormStartPosition.CenterParent;
            MinimizeBox=false;
            ShowInTaskbar=false;
            AutoScaleMode=AutoScaleMode.Font;

            foreach(string line in current.Lines()) {
                int separator=line.IndexOf('=');
                values.Add(line.Substring(0,separator),line.Substring(separator+1));
            }

            var basic=AddPage("基本信息");
            AddText(basic,"工位编号","Station");
            AddText(basic,"操作员","Operator");
            AddNumber(basic,"通用超时","TimeoutSeconds","秒（10～120）");

            var radio=AddPage("电池与蓝牙");
            AddNumber(radio,"蓝牙连接时间","ScanSeconds","秒（5～120）");
            AddRange(radio,"电池电压范围","BatMin","BatMax","mV");
            AddNumber(radio,"平均 RSSI 下限","RssiAverageMin","dBm（−127～0）");
            AddNumber(radio,"RSSI 采样次数","RssiSamples","次（1～100）");

            var audio=AddPage("音频");
            AddNumber(audio,"录音时长","RecordingSeconds","秒（10～120）");
            AddRange(audio,"幅值范围","AmpMin","AmpMax","dBFS",false);
            AddRange(audio,"频率范围","FreqMin","FreqMax","Hz",false);
            AddNumber(audio,"信噪比下限","SnrMin","dB",false);
            AddNumber(audio,"总谐波失真上限","ThdMax","%",false);
            AddNumber(audio,"丢帧率上限","LossMax","%",false);
            var advanced=new CheckBox {Text="显示高级设置",AutoSize=true};
            AddRow(audio,"",advanced);
            var decoderRow=Line();
            decoderRow.Controls.Add(AddInput("SbcDecoder","SBC 解码器路径",290));
            var decoderCaption=AddRow(audio,"SBC 解码器路径",decoderRow);
            decoderRow.Visible=decoderCaption.Visible=false;
            advanced.CheckedChanged+=delegate {
                decoderRow.Visible=decoderCaption.Visible=advanced.Checked;
            };

            var infrared=AddPage("红外与按键");
            AddInfrared(infrared,"K1 电视电源码","IrTxK1");
            AddInfrared(infrared,"K2 机顶盒电源码","IrTxK2");
            AddInfrared(infrared,"接收 NEC 码","IrK1");
            AddInfrared(infrared,"接收 RC6 码","IrK2");
            AddNumber(infrared,"按键测试超时","KeySeconds","秒（30～300）");
            AddKeys(infrared,current.KeyMask());
            confirmed.Checked=current.Confirmed;

            var buttons=Line();
            var cancel=new Button {Text="取消",DialogResult=DialogResult.Cancel,AutoSize=true,MinimumSize=new Size(86,32)};
            var apply=new Button {Text="保存",AutoSize=true,MinimumSize=new Size(86,32)};
            buttons.FlowDirection=FlowDirection.RightToLeft;
            buttons.Dock=DockStyle.Fill;
            buttons.Controls.AddRange(new Control[]{apply,cancel});
            apply.Click+=delegate {SaveConfiguration(current,save);};
            AcceptButton=apply;
            CancelButton=cancel;

            var layout=new TableLayoutPanel {Dock=DockStyle.Fill,ColumnCount=1,RowCount=4,Padding=new Padding(12)};
            layout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
            layout.RowStyles.Add(new RowStyle(SizeType.Percent,100));
            layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            layout.Controls.Add(tabs,0,0);
            layout.Controls.Add(error,0,1);
            layout.Controls.Add(confirmed,0,2);
            layout.Controls.Add(buttons,0,3);
            Controls.Add(layout);
        }

        TableLayoutPanel AddPage(string title) {
            var tab=new TabPage(title) {UseVisualStyleBackColor=true,AutoScroll=true};
            var grid=new TableLayoutPanel {Dock=DockStyle.Top,ColumnCount=2,AutoSize=true,Padding=new Padding(12)};
            grid.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute,126));
            grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
            tab.Controls.Add(grid);
            tabs.TabPages.Add(tab);
            return grid;
        }

        static FlowLayoutPanel Line() {
            return new FlowLayoutPanel {AutoSize=true,AutoSizeMode=AutoSizeMode.GrowAndShrink,WrapContents=false,Margin=new Padding(0)};
        }

        static Label Caption(string text) {
            return new Label {Text=text,AutoSize=true,Margin=new Padding(4,7,6,5)};
        }

        static Label AddRow(TableLayoutPanel grid,string label,Control control) {
            int row=grid.RowCount++;
            grid.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            var caption=Caption(label);
            grid.Controls.Add(caption,0,row);
            grid.Controls.Add(control,1,row);
            return caption;
        }

        void Changed() {
            confirmed.Checked=false;
            error.Text="";
        }

        TextBox AddInput(string key,string name,int width,bool numeric=false,bool integer=true) {
            var box=new TextBox {Text=values[key],Width=width,AccessibleName=name,
                TextAlign=numeric?HorizontalAlignment.Right:HorizontalAlignment.Left};
            box.TextChanged+=delegate {Changed();};
            inputs.Add(key,box);
            readFields.Add(lines=>{
                string text=numeric?box.Text.Trim():box.Text;
                if(numeric && !IsNumber(text,integer))
                    return ShowError(key,name+(integer?"需要填整数。":"需要填有效数值，可使用小数点。"));
                lines.Add(key+"="+text);
                return true;
            });
            return box;
        }

        static bool IsNumber(string value,bool integer) {
            var culture=CultureInfo.InvariantCulture;
            int whole;
            double number;
            return integer?Int32.TryParse(value,NumberStyles.Integer,culture,out whole):
                Double.TryParse(value,NumberStyles.Float,culture,out number) && !Double.IsInfinity(number) && !Double.IsNaN(number);
        }

        void AddText(TableLayoutPanel grid,string label,string key) {
            var row=Line();
            row.Controls.Add(AddInput(key,label,290));
            AddRow(grid,label,row);
        }

        void AddNumber(TableLayoutPanel grid,string label,string key,string units,bool integer=true) {
            var row=Line();
            row.Controls.Add(AddInput(key,label,86,true,integer));
            row.Controls.Add(Caption(units));
            AddRow(grid,label,row);
        }

        void AddRange(TableLayoutPanel grid,string label,string min,string max,string units,bool integer=true) {
            var row=Line();
            row.Controls.Add(AddInput(min,label+"下限",86,true,integer));
            row.Controls.Add(Caption("～"));
            row.Controls.Add(AddInput(max,label+"上限",86,true,integer));
            row.Controls.Add(Caption(units));
            AddRow(grid,label,row);
        }

        void AddInfrared(TableLayoutPanel grid,string label,string key) {
            string[] initial=values[key].Split(',');
            var row=Line();
            var protocol=new ComboBox {DropDownStyle=ComboBoxStyle.DropDownList,Width=80,AccessibleName=label+"协议"};
            protocol.Items.AddRange(new object[]{"NEC","RC6"});
            protocol.SelectedItem=initial[0];
            protocol.SelectedIndexChanged+=delegate {Changed();};
            var first=new TextBox {Width=50,Text=initial.Length>1?initial[1]:"",CharacterCasing=CharacterCasing.Upper,
                AccessibleName=label+"第 1 字节"};
            var second=new TextBox {Width=50,Text=initial.Length>2?initial[2]:"",CharacterCasing=CharacterCasing.Upper,
                AccessibleName=label+"第 2 字节"};
            first.TextChanged+=delegate {Changed();};
            second.TextChanged+=delegate {Changed();};
            row.Controls.AddRange(new Control[]{protocol,first,second,Caption("十六进制，每格 2 位")});
            AddRow(grid,label,row);
            inputs.Add(key,protocol);
            inputs.Add(key+".first",first);
            inputs.Add(key+".second",second);
            readFields.Add(lines=>{
                if(protocol.SelectedIndex<0)return ShowError(key,label+"请选择协议。");
                byte code;
                string a=first.Text.Trim(),b=second.Text.Trim();
                if(a.Length!=2 || !Byte.TryParse(a,NumberStyles.AllowHexSpecifier,CultureInfo.InvariantCulture,out code))
                    return ShowError(key+".first",label+"第 1 字节请输入两位十六进制。");
                if(b.Length!=2 || !Byte.TryParse(b,NumberStyles.AllowHexSpecifier,CultureInfo.InvariantCulture,out code))
                    return ShowError(key+".second",label+"第 2 字节请输入两位十六进制。");
                lines.Add(key+"="+protocol.Text+","+a+","+b);
                return true;
            });
        }

        void AddKeys(TableLayoutPanel grid,uint selected) {
            var actions=Line();
            var selectAll=new Button {Text="全选",AutoSize=true};
            var clear=new Button {Text="清空",AutoSize=true};
            actions.Controls.AddRange(new Control[]{selectAll,clear,keyCount});
            AddRow(grid,"待测按键",actions);
            var matrix=new TableLayoutPanel {AutoSize=true,ColumnCount=6,Margin=new Padding(0,4,0,0)};
            for(int i=0;i<matrix.ColumnCount;i++)matrix.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            for(int i=0;i<keys.Length;i++) {
                var toggle=new CheckBox {Text="K"+(i+1),AutoSize=true,Checked=(selected&(1u<<i))!=0};
                keys[i]=toggle;
                matrix.Controls.Add(toggle,i%matrix.ColumnCount,i/matrix.ColumnCount);
            }
            foreach(CheckBox toggle in keys)toggle.CheckedChanged+=delegate {Changed();UpdateKeyCount();};
            UpdateKeyCount();
            selectAll.Click+=delegate {foreach(CheckBox toggle in keys)toggle.Checked=true;};
            clear.Click+=delegate {foreach(CheckBox toggle in keys)toggle.Checked=false;};
            AddRow(grid,"",matrix);
            inputs.Add("Keys",keys[0]);
            readFields.Add(lines=>{
                var chosen=new List<int>();
                for(int i=0;i<keys.Length;i++)if(keys[i].Checked)chosen.Add(i+1);
                lines.Add("Keys="+String.Join(",",chosen));
                return true;
            });
        }

        void UpdateKeyCount() {
            keyCount.Text="已选 "+Array.FindAll(keys,key=>key.Checked).Length+"/"+keys.Length;
        }

        bool ShowError(string key,string message) {
            error.Text=message;
            Control input;
            if(inputs.TryGetValue(key,out input)) {
                for(Control parent=input.Parent;parent!=null;parent=parent.Parent) {
                    var page=parent as TabPage;
                    if(page==null)continue;
                    tabs.SelectedTab=page;
                    page.ScrollControlIntoView(input);
                    break;
                }
                input.Focus();
            }
            return false;
        }

        void SaveConfiguration(StationLimits current,Action<StationLimits> save) {
            var lines=new List<string>();
            foreach(var read in readFields)if(!read(lines))return;
            StationLimits updated=StationLimits.Parse(lines).WithProjects(current.Order());
            string invalid=updated.InvalidField();
            if(invalid!=null) {
                ShowError(invalid,ValidationMessage(invalid));
                return;
            }
            updated.Confirmed=confirmed.Checked;
            try {
                save(updated);
            } catch(IOException ex) {
                error.Text="工位配置保存失败："+ex.Message;
                return;
            } catch(UnauthorizedAccessException ex) {
                error.Text="工位配置保存失败："+ex.Message;
                return;
            }
            SavedLimits=updated;
            DialogResult=DialogResult.OK;
        }

        static string ValidationMessage(string key) {
            switch(key) {
                case "Station": return "请输入工位编号。";
                case "TimeoutSeconds": return "通用超时需在 10～120 秒之间。";
                case "RecordingSeconds": return "录音时长需在 10～120 秒之间。";
                case "ScanSeconds": return "蓝牙连接时间需在 5～120 秒之间。";
                case "IrTxK1": return "K1 电视电源码需为 NEC/RC6 加两组两位十六进制数。";
                case "IrTxK2": return "K2 机顶盒电源码需为 NEC/RC6 加两组两位十六进制数。";
                case "IrK1": return "接收 NEC 码需为 NEC/RC6 加两组两位十六进制数。";
                case "IrK2": return "接收 RC6 码需为 NEC/RC6 加两组两位十六进制数。";
                case "KeySeconds": return "按键测试超时需在 30～300 秒之间。";
                case "RssiAverageMin": return "平均 RSSI 下限需在 −127～0 dBm 之间。";
                case "RssiSamples": return "RSSI 采样次数需在 1～100 次之间。";
                case "BatMin": return "电池电压下限必须大于 0。";
                case "BatMax": return "电池电压上限必须大于下限。";
                case "FreqMin": return "频率下限必须大于 0。";
                case "FreqMax": return "频率上限必须大于下限，且小于 8000 Hz。";
                case "AmpMin": return "幅值下限必须小于上限。";
                case "AmpMax": return "幅值上限不能大于 0 dBFS。";
                case "SnrMin": return "信噪比下限不能小于 0 dB。";
                case "ThdMax": return "总谐波失真上限需在 0～100% 之间。";
                case "LossMax": return "丢帧率上限需在 0～100% 之间。";
                case "Keys": return "请至少勾选一个待测按键。";
                default: return "请检查工位配置。";
            }
        }

        protected override void Dispose(bool disposing) {
            base.Dispose(disposing);
            if(disposing)uiFont.Dispose();
        }
    }
}
