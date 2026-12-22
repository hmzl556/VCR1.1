using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Reflection;
using System.Windows.Forms;

namespace VcrFactory {
    // Source coordinates refer to the customer's 852 x 837 product drawing.
    // Only the middle/front view is drawn. Each region is the schematic K number
    // from bleuart/inc/key_ids.h, not the visual order of the buttons.
    // Untested regions have black outlines. Passed regions use a translucent fill.
    internal sealed class RemoteKeyPanel : Control {
        static readonly Rectangle Crop=new Rectangle(260,59,208,768);
        static readonly Color Passed=Color.FromArgb(92,0,235,68);
        readonly Bitmap reference;
        readonly GraphicsPath[] regions=new GraphicsPath[29];
        readonly ToolTip tips=new ToolTip();
        uint testedMask;
        int hovered;
        static readonly string[] Names={"电视机电源","机顶盒电源","确定","频道-","上","下","音量-","左","右","音量+","回看","OTT 业务","主页","静音","1","语音","频道+","菜单","返回","2","3","4","机顶盒业务","5","6","7","8","9","0"};

        public RemoteKeyPanel() {
            SetStyle(ControlStyles.UserPaint|ControlStyles.AllPaintingInWmPaint|ControlStyles.OptimizedDoubleBuffer|ControlStyles.ResizeRedraw,true);
            BackColor=Color.White;
            using(Stream s=Assembly.GetExecutingAssembly().GetManifestResourceStream("VCRFactory.RemoteReference")) {
                if(s==null)throw new InvalidOperationException("Remote reference image missing");
                using(Image source=Image.FromStream(s)) {
                    if(source.Width!=852||source.Height!=837)throw new InvalidOperationException("Unexpected remote reference size");
                    reference=new Bitmap(source);
                }
            }
            DefineRegions();
        }
        public uint TestedMask {
            get{return testedMask;}
            set{uint next=value&0x1fffffffu;if(testedMask!=next){testedMask=next;Invalidate();}}
        }
        static GraphicsPath Round(float x,float y,float w,float h,float r) {
            var p=new GraphicsPath();float d=2*r;
            p.AddArc(x,y,d,d,180,90);p.AddArc(x+w-d,y,d,d,270,90);
            p.AddArc(x+w-d,y+h-d,d,d,0,90);p.AddArc(x,y+h-d,d,d,90,90);p.CloseFigure();return p;
        }
        static GraphicsPath Oval(float x,float y,float w,float h){var p=new GraphicsPath();p.AddEllipse(x,y,w,h);return p;}
        // The four logical directions are sectors of the physical navigation ring.
        // Leave a 4 px gutter outside the circular OK key for the ring separator.
        static GraphicsPath Sector(int direction) {
            var p=new GraphicsPath();
            const float left=342.787f,right=385.213f,top=245.787f,bottom=288.213f;
            switch(direction) {
                case 0:p.AddBezier(315,218,332,192,396,192,414,218);p.AddLine(414,218,right,top);p.AddArc(334,237,60,60,-45,-90);break;
                case 1:p.AddBezier(414,218,441,238,441,296,414,317);p.AddLine(414,317,right,bottom);p.AddArc(334,237,60,60,45,-90);break;
                case 2:p.AddBezier(414,317,396,344,332,344,315,317);p.AddLine(315,317,left,bottom);p.AddArc(334,237,60,60,135,-90);break;
                case 3:p.AddBezier(315,317,288,296,288,238,315,218);p.AddLine(315,218,left,top);p.AddArc(334,237,60,60,-135,-90);break;
            }
            p.CloseFigure();return p;
        }
        // Each rocker has two physical switch positions; leave the printed
        // volume/channel word between the two outlines unobstructed.
        static GraphicsPath Rocker(float x,float y,float w,float h,bool top) {
            var p=new GraphicsPath();float d=w;
            if(top){p.AddArc(x,y,d,d,180,180);p.AddLine(x+w,y+d/2,x+w,y+h);p.AddLine(x+w,y+h,x,y+h);p.AddLine(x,y+h,x,y+d/2);}
            else{p.AddLine(x,y,x+w,y);p.AddLine(x+w,y,x+w,y+h-d/2);p.AddArc(x,y+h-d,d,d,0,180);p.AddLine(x,y+h-d/2,x,y);}
            p.CloseFigure();return p;
        }
        void Put(int k,GraphicsPath p){regions[k-1]=p;}
        void DefineRegions() {
            Put(1,Oval(401,90,43,43));                         // right red power
            Put(2,Round(284,90,41,42,15));                    // left black power
            Put(3,Oval(338,241,52,52));
            Put(4,Rocker(410,462,35,39,false));               // CH-
            Put(5,Sector(0));Put(6,Sector(2));
            Put(7,Rocker(285,462,34,39,false));               // VOL-
            Put(8,Sector(3));Put(9,Sector(1));
            Put(10,Rocker(285,405,34,39,true));                // VOL+
            Put(11,Round(284,648,43,31,9));                    // replay
            Put(12,Oval(401,153,43,42));                       // OTT
            Put(13,Round(343,352,42,42,14));                   // home
            Put(14,Round(402,648,43,31,9));                    // mute
            Put(15,Round(284,516,43,31,9));                    // 1
            Put(16,Oval(332,420,64,64));                       // microphone
            Put(17,Rocker(410,405,35,39,true));                // CH+
            Put(18,Round(403,352,42,42,14));                   // menu
            Put(19,Round(285,352,41,42,14));                   // back
            Put(20,Round(343,516,43,31,9));                    // 2
            Put(21,Round(402,516,43,31,9));                    // 3
            Put(22,Round(284,560,43,31,9));                    // 4
            Put(23,Round(284,153,41,42,15));                   // green business
            Put(24,Round(343,560,43,31,9));                    // 5
            Put(25,Round(402,560,43,31,9));                    // 6
            Put(26,Round(284,604,43,31,9));                    // 7
            Put(27,Round(343,604,43,31,9));                    // 8
            Put(28,Round(402,604,43,31,9));                    // 9
            Put(29,Round(343,648,43,31,9));                    // 0
        }
        RectangleF ImageRect(Rectangle bounds) {
            float s=Math.Min(Math.Max(1,bounds.Width-16)/(float)Crop.Width,Math.Max(1,bounds.Height-16)/(float)Crop.Height);
            return new RectangleF(bounds.X+(bounds.Width-Crop.Width*s)/2,bounds.Y+(bounds.Height-Crop.Height*s)/2,Crop.Width*s,Crop.Height*s);
        }
        void DrawRemote(Graphics g,Rectangle bounds) {
            g.Clear(Color.White);
            RectangleF dst=ImageRect(bounds);float scale=dst.Width/Crop.Width;
            if(scale<=0)return;
            GraphicsState saved=g.Save();
            try {
                g.InterpolationMode=InterpolationMode.HighQualityBicubic;g.SmoothingMode=SmoothingMode.AntiAlias;g.PixelOffsetMode=PixelOffsetMode.HighQuality;
                g.TranslateTransform(dst.X,dst.Y);g.ScaleTransform(scale,scale);g.TranslateTransform(-Crop.X,-Crop.Y);
                // Clip the front body, removing the technical drawing's thin
                // dimension-line fragments at the crop's top and bottom edges.
                using(var body=Round(260.7f,60.3f,205.7f,765.3f,24f))g.SetClip(body,CombineMode.Intersect);
                g.DrawImage(reference,Crop,Crop,GraphicsUnit.Pixel);
                float line=Math.Max(2.5f,2.2f/scale);
                using(var blackHalo=new Pen(Color.FromArgb(230,236,240),line+1.1f/scale))
                using(var black=new Pen(Color.Black,line))
                using(var fill=new SolidBrush(Passed)) {
                    blackHalo.LineJoin=black.LineJoin=LineJoin.Round;
                    for(int i=0;i<29;i++)if((testedMask&(1u<<i))!=0)g.FillPath(fill,regions[i]);
                    for(int i=0;i<29;i++)if((testedMask&(1u<<i))==0){g.DrawPath(blackHalo,regions[i]);g.DrawPath(black,regions[i]);}
                }
            }finally{g.Restore(saved);}
        }
        protected override void OnPaint(PaintEventArgs e){base.OnPaint(e);DrawRemote(e.Graphics,ClientRectangle);}
        int KeyAt(PointF source){for(int i=0;i<29;i++)if(regions[i].IsVisible(source))return i+1;return 0;}
        protected override void OnMouseMove(MouseEventArgs e) {
            base.OnMouseMove(e);RectangleF r=ImageRect(ClientRectangle);float s=r.Width/Crop.Width;
            int k=r.Contains(e.Location)?KeyAt(new PointF(Crop.X+(e.X-r.X)/s,Crop.Y+(e.Y-r.Y)/s)):0;
            if(k==hovered)return;hovered=k;tips.SetToolTip(this,k==0?"":"K"+k+" "+Names[k-1]+(((testedMask&(1u<<(k-1)))!=0)?"（已测试）":"（未测试）"));
        }
        protected override void Dispose(bool disposing){if(disposing){tips.Dispose();reference.Dispose();foreach(var p in regions)if(p!=null)p.Dispose();}base.Dispose(disposing);}
        internal bool VerifyRegions() {
            // Each point is a specific physical key center; all 29 must map uniquely.
            PointF[] centers={new PointF(423,110),new PointF(304,110),new PointF(364,267),new PointF(427,481),new PointF(364,214),new PointF(364,321),new PointF(302,481),new PointF(310,267),new PointF(418,267),new PointF(302,423),new PointF(305,664),new PointF(422,174),new PointF(364,373),new PointF(423,664),new PointF(305,531),new PointF(364,452),new PointF(427,423),new PointF(424,373),new PointF(305,373),new PointF(364,531),new PointF(423,531),new PointF(305,575),new PointF(305,174),new PointF(364,575),new PointF(423,575),new PointF(305,620),new PointF(364,620),new PointF(423,620),new PointF(364,664)};
            for(int i=0;i<29;i++)if(regions[i]==null||!Crop.Contains(Rectangle.Ceiling(regions[i].GetBounds()))||KeyAt(centers[i])!=i+1)return false;
            using(var ok=Oval(338,241,52,52))
            for(int direction=0;direction<4;direction++)
            using(var sector=Sector(direction))
            using(var overlap=new Region(ok)) {
                overlap.Intersect(sector);
                using(var transform=new Matrix()) if(overlap.GetRegionScans(transform).Length!=0)return false;
            }
            return true;
        }
        internal void SavePreview(string path,uint mask) {
            TestedMask=mask;
            using(var bmp=new Bitmap(300,800,PixelFormat.Format32bppArgb))using(var g=Graphics.FromImage(bmp)){DrawRemote(g,new Rectangle(0,0,bmp.Width,bmp.Height));bmp.Save(path,ImageFormat.Png);}
        }
    }
}
