using System;
using System.Drawing;
using System.Globalization;
using System.Windows.Forms;

namespace VcrFactory {
    internal sealed class WaveformView : UserControl {
        readonly PlotSurface plot=new PlotSurface {Dock=DockStyle.Fill,BackColor=Color.White};
        readonly TrackBar progress=new TrackBar {
            Dock=DockStyle.Fill,AutoSize=false,TickStyle=TickStyle.None,AccessibleName="录音播放进度"
        };
        readonly Label time=new Label {Dock=DockStyle.Right,Width=124,TextAlign=ContentAlignment.MiddleRight};
        readonly Button zoomOut=new Button {Text="−",Width=29,AccessibleName="缩小波形"};
        readonly Button zoomIn=new Button {Text="+",Width=29,AccessibleName="放大波形"};
        readonly Button full=new Button {Text="全览",Width=47,AccessibleName="显示完整波形"};
        double[] samples;
        Bitmap trace;
        int first, visible, position, liveElapsed=-1;
        const int MinimumZoomSamples=AudioMetrics.SampleRate/10;

        public WaveformView() {
            BorderStyle=BorderStyle.FixedSingle;
            var strip=new Panel {Dock=DockStyle.Bottom,Height=30,Padding=new Padding(3,1,5,1)};
            var zoom=new FlowLayoutPanel {Dock=DockStyle.Left,Width=111,WrapContents=false};
            foreach(Button button in new[]{zoomOut,zoomIn,full}) {
                button.Height=26;
                button.Margin=new Padding(0,0,2,0);
                zoom.Controls.Add(button);
            }
            strip.Controls.Add(progress);
            strip.Controls.Add(time);
            strip.Controls.Add(zoom);
            Controls.Add(plot);
            Controls.Add(strip);
            zoomOut.Click+=delegate {Zoom(false,position);};
            zoomIn.Click+=delegate {Zoom(true,position);};
            full.Click+=delegate {SetViewport(0,samples.Length);};
            progress.Scroll+=delegate {Seek(progress.Value);};
            plot.Paint+=DrawPlot;
            plot.Resize+=delegate {InvalidateTrace();};
            plot.MouseDown+=delegate(object sender,MouseEventArgs e) {
                if(!HasRecording || e.Button!=MouseButtons.Left)return;
                plot.Focus();
                Seek(SampleAt(e.X));
            };
            plot.MouseWheel+=delegate(object sender,MouseEventArgs e) {
                if(HasRecording && e.Delta!=0)Zoom(e.Delta>0,SampleAt(e.X));
            };
            SetRecording(null);
        }

        public event Action<int> SeekRequested;
        public double[] Recording {get; private set;}
        public bool HasRecording {get {return Recording!=null && Recording.Length>0;}}
        public int Position {get {return position;}}
        internal string TimeText {get {return time.Text;}}

        public void SetLiveSamples(double[] data) {
            samples=data;
            SetViewport(0,data.Length);
            InvalidateTrace();
        }

        public void SetLiveElapsed(int samples) {
            if(HasRecording || samples==liveElapsed)return;
            liveElapsed=samples;
            time.Text=samples<0?"—":"已录 "+FormatTime(samples);
        }

        public void SetRecording(double[] data) {
            Recording=samples=data;
            liveElapsed=-1;
            position=0;
            progress.Value=0;
            progress.Maximum=HasRecording?Recording.Length:1;
            progress.SmallChange=AudioMetrics.SampleRate/20;
            progress.LargeChange=AudioMetrics.SampleRate/2;
            progress.Enabled=HasRecording;
            plot.Cursor=HasRecording?Cursors.Cross:Cursors.Default;
            SetViewport(0,HasRecording?Recording.Length:0);
            InvalidateTrace();
            UpdateTime();
        }

        public void SetPosition(int sample) {
            if(!HasRecording)return;
            position=Math.Max(0,Math.Min(sample,Recording.Length));
            if(position<first || position>first+visible ||
                (position==first+visible && position<Recording.Length)) {
                int next=position<first?position-visible/2:position;
                SetViewport(next,visible);
            }
            progress.Value=position;
            UpdateTime();
            plot.Invalidate();
        }

        void Seek(int sample) {
            if(!HasRecording)return;
            SetPosition(sample);
            var handler=SeekRequested;
            if(handler!=null)handler(position);
        }

        int SampleAt(int x) {
            int width=Math.Max(1,plot.ClientSize.Width-1);
            return first+(int)((long)Math.Max(0,Math.Min(x,width))*visible/width);
        }

        void Zoom(bool inward,int anchor) {
            if(!HasRecording)return;
            int oldWidth=visible;
            int newWidth=inward?Math.Max(MinimumZoomSamples,oldWidth/2):Math.Min(Recording.Length,oldWidth*2);
            newWidth=Math.Min(newWidth,Recording.Length);
            // Keep the anchor under the pointer (or center on the playhead if it is outside the view).
            int relative=anchor<first || anchor>first+visible?newWidth/2:
                (int)((long)(anchor-first)*newWidth/oldWidth);
            SetViewport(anchor-relative,newWidth);
        }

        void SetViewport(int start,int size) {
            int length=samples==null?0:samples.Length;
            int next=Math.Max(0,Math.Min(start,length-size));
            if(first!=next || visible!=size) {
                first=next;
                visible=size;
                InvalidateTrace();
            }
            bool zoomed=HasRecording && visible<length;
            zoomOut.Enabled=full.Enabled=zoomed;
            zoomIn.Enabled=HasRecording && visible>MinimumZoomSamples;
        }

        void UpdateTime() {
            time.Text=HasRecording?FormatTime(position)+" / "+FormatTime(Recording.Length):"—";
        }

        static string FormatTime(int sample) {
            return TimeSpan.FromSeconds((double)sample/AudioMetrics.SampleRate)
                .ToString(@"m\:ss\.ff",CultureInfo.InvariantCulture);
        }

        void DrawPlot(object sender,PaintEventArgs e) {
            int width=plot.ClientSize.Width,height=plot.ClientSize.Height;
            if(width<=0 || height<=0)return;
            if(trace==null)trace=DrawTrace(width,height);
            e.Graphics.DrawImageUnscaled(trace,0,0);
            if(!HasRecording || position<first || position>first+visible)return;
            int x=(int)((long)(position-first)*(width-1)/visible);
            e.Graphics.DrawLine(Pens.Firebrick,x,0,x,height-1);
        }

        Bitmap DrawTrace(int width,int height) {
            var bitmap=new Bitmap(width,height);
            using(var g=Graphics.FromImage(bitmap)) {
                g.Clear(Color.White);
                int center=height/2;
                g.DrawLine(Pens.LightGray,0,center,width-1,center);
                if(visible==0) {
                    g.DrawString("PCM 波形",Font,Brushes.Gray,5,4);
                    return bitmap;
                }
                float previous=center;
                for(int x=0;x<width;x++) {
                    int from=first+(int)((long)x*visible/width);
                    int to=first+(int)((long)(x+1)*visible/width);
                    double low=samples[from],high=low;
                    for(int i=from+1;i<to;i++) {
                        low=Math.Min(low,samples[i]);
                        high=Math.Max(high,samples[i]);
                    }
                    float upper=(float)((1-high)*center),lower=(float)((1-low)*center);
                    if(x>0 && visible<=width)g.DrawLine(Pens.SteelBlue,x-1,previous,x,upper);
                    else g.DrawLine(Pens.SteelBlue,x,upper,x,Math.Max(upper+1,lower));
                    previous=upper;
                }
                if(HasRecording && visible<samples.Length) {
                    string ending=FormatTime(first+visible);
                    g.DrawString(FormatTime(first),Font,Brushes.DimGray,3,2);
                    g.DrawString(ending,Font,Brushes.DimGray,width-g.MeasureString(ending,Font).Width-3,2);
                }
            }
            return bitmap;
        }

        void InvalidateTrace() {
            if(trace!=null){trace.Dispose();trace=null;}
            plot.Invalidate();
        }

        protected override void Dispose(bool disposing) {
            if(disposing && trace!=null)trace.Dispose();
            base.Dispose(disposing);
        }

        sealed class PlotSurface : Control {
            public PlotSurface() {
                SetStyle(ControlStyles.UserPaint|ControlStyles.AllPaintingInWmPaint|
                    ControlStyles.OptimizedDoubleBuffer|ControlStyles.ResizeRedraw|ControlStyles.Selectable,true);
                TabStop=true;
            }
        }
    }
}
