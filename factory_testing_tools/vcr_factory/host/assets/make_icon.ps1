# Original VCR factory application icon, generated locally with GDI+.
# The same vector geometry is rendered at native Windows icon resolutions.
$ErrorActionPreference = 'Stop'
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;

public static class VcrIconGenerator
{
    static readonly Color Navy = Color.FromArgb(20, 47, 65);
    static readonly Color White = Color.FromArgb(246, 250, 253);
    static readonly Color Teal = Color.FromArgb(35, 195, 161);

    static GraphicsPath Rounded(float x, float y, float w, float h, float r)
    {
        var p = new GraphicsPath();
        float d = 2*r;
        p.AddArc(x,y,d,d,180,90); p.AddArc(x+w-d,y,d,d,270,90);
        p.AddArc(x+w-d,y+h-d,d,d,0,90); p.AddArc(x,y+h-d,d,d,90,90);
        p.CloseFigure(); return p;
    }

    static void FillRounded(Graphics g, Brush b, float x, float y, float w, float h, float r)
    {
        using(var path=Rounded(x,y,w,h,r)) g.FillPath(b,path);
    }

    static Bitmap Draw(int size)
    {
        var bmp=new Bitmap(size,size,PixelFormat.Format32bppArgb);
        using(var g=Graphics.FromImage(bmp))
        using(var navy=new SolidBrush(Navy))
        using(var white=new SolidBrush(White))
        using(var teal=new SolidBrush(Teal))
        using(var signal=new Pen(Teal,11))
        using(var check=new Pen(Navy,13)) {
            g.Clear(Color.Transparent);
            g.SmoothingMode=SmoothingMode.AntiAlias;
            g.PixelOffsetMode=PixelOffsetMode.HighQuality;
            g.ScaleTransform(size/256f,size/256f);
            // Strong, simple silhouette for Explorer list view and taskbar.
            FillRounded(g,navy,8,8,240,240,52);
            FillRounded(g,white,49,35,100,186,30);
            g.FillEllipse(navy,66,52,17,17);
            g.FillEllipse(navy,82,82,34,34);
            g.FillEllipse(white,93,93,12,12);
            FillRounded(g,navy,67,132,24,14,6);
            FillRounded(g,navy,107,132,24,14,6);
            FillRounded(g,navy,67,159,24,14,6);
            FillRounded(g,navy,107,159,24,14,6);
            // Wireless signal arcs; omit fine detail on very small icons.
            if(size>=24) {
                signal.StartCap=signal.EndCap=LineCap.Round;
                g.DrawArc(signal,139,41,65,65,-86,82);
                g.DrawArc(signal,145,60,39,39,-85,80);
                g.FillEllipse(teal,145,91,11,11);
            }
            // Inspection result badge with a dark outline and a bold check.
            g.FillEllipse(navy,121,119,112,112);
            g.FillEllipse(teal,129,127,96,96);
            check.StartCap=check.EndCap=LineCap.Round; check.LineJoin=LineJoin.Round;
            g.DrawLines(check,new[]{new PointF(151,174),new PointF(169,191),new PointF(204,156)});
        }
        return bmp;
    }

    static byte[] Dib(Bitmap bmp)
    {
        int n=bmp.Width, maskStride=((n+31)/32)*4;
        using(var ms=new MemoryStream()) using(var w=new BinaryWriter(ms)) {
            w.Write(40); w.Write(n); w.Write(n*2); w.Write((ushort)1); w.Write((ushort)32);
            w.Write(0); w.Write(n*n*4+maskStride*n); w.Write(0); w.Write(0); w.Write(0); w.Write(0);
            for(int y=n-1;y>=0;y--) for(int x=0;x<n;x++) {
                Color c=bmp.GetPixel(x,y); w.Write(c.B); w.Write(c.G); w.Write(c.R); w.Write(c.A);
            }
            for(int y=n-1;y>=0;y--) {
                byte[] row=new byte[maskStride];
                for(int x=0;x<n;x++) if(bmp.GetPixel(x,y).A==0) row[x/8]|=(byte)(0x80>>(x%8));
                w.Write(row);
            }
            return ms.ToArray();
        }
    }

    public static void Generate(string dir)
    {
        int[] sizes={16,20,24,32,40,48,64,128,256};
        byte[][] images=new byte[sizes.Length][];
        for(int i=0;i<sizes.Length;i++) using(var bmp=Draw(sizes[i])) {
            if(sizes[i]==256) {
                using(var ms=new MemoryStream()) {bmp.Save(ms,ImageFormat.Png);images[i]=ms.ToArray();}
                bmp.Save(Path.Combine(dir,"VCRFactory.png"),ImageFormat.Png);
            } else images[i]=Dib(bmp);
        }
        using(var w=new BinaryWriter(File.Create(Path.Combine(dir,"VCRFactory.ico")))) {
            w.Write((ushort)0);w.Write((ushort)1);w.Write((ushort)sizes.Length);
            int offset=6+16*sizes.Length;
            for(int i=0;i<sizes.Length;i++) {
                w.Write((byte)(sizes[i]%256));w.Write((byte)(sizes[i]%256));w.Write((byte)0);w.Write((byte)0);
                w.Write((ushort)1);w.Write((ushort)32);w.Write(images[i].Length);w.Write(offset);offset+=images[i].Length;
            }
            foreach(var image in images) w.Write(image);
        }
    }
}
'@
[VcrIconGenerator]::Generate($PSScriptRoot)
