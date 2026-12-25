# Original VCR1 firmware merge tool icon, generated locally with GDI+.
# Same palette and badge language as the VCR factory test tool icon.
$ErrorActionPreference = 'Stop'
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;

public static class VcrHexMergeIconGenerator
{
    static readonly Color Navy = Color.FromArgb(20, 47, 65);
    static readonly Color White = Color.FromArgb(246, 250, 253);
    static readonly Color Teal = Color.FromArgb(35, 195, 161);

    static GraphicsPath Rounded(float x, float y, float w, float h, float r)
    {
        var p = new GraphicsPath();
        float d = 2 * r;
        p.AddArc(x, y, d, d, 180, 90);
        p.AddArc(x + w - d, y, d, d, 270, 90);
        p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
        p.AddArc(x, y + h - d, d, d, 90, 90);
        p.CloseFigure();
        return p;
    }

    static void FillRounded(Graphics g, Brush b, float x, float y, float w, float h, float r)
    {
        using (var path = Rounded(x, y, w, h, r)) g.FillPath(b, path);
    }

    static Bitmap Draw(int size)
    {
        var bmp = new Bitmap(size, size, PixelFormat.Format32bppArgb);
        using (var g = Graphics.FromImage(bmp))
        using (var navy = new SolidBrush(Navy))
        using (var white = new SolidBrush(White))
        using (var teal = new SolidBrush(Teal))
        using (var merge = new Pen(Teal, 11))
        using (var check = new Pen(Navy, 14))
        {
            g.Clear(Color.Transparent);
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            g.ScaleTransform(size / 256f, size / 256f);

            FillRounded(g, navy, 8, 8, 240, 240, 52);

            // Two firmware image blocks on the left.
            FillRounded(g, white, 34, 40, 86, 72, 17);
            FillRounded(g, white, 34, 144, 86, 72, 17);

            if (size >= 32)
            {
                FillRounded(g, navy, 49, 56, 54, 8, 4);
                FillRounded(g, navy, 49, 72, 40, 8, 4);
                FillRounded(g, navy, 49, 88, 48, 8, 4);
                FillRounded(g, navy, 49, 160, 54, 8, 4);
                FillRounded(g, navy, 49, 176, 40, 8, 4);
                FillRounded(g, navy, 49, 192, 48, 8, 4);
            }

            // Merge paths from both inputs into the verified output badge.
            if (size >= 24)
            {
                merge.StartCap = merge.EndCap = LineCap.Round;
                g.DrawLine(merge, 114, 76, 137, 131);
                g.DrawLine(merge, 116, 180, 145, 180);
            }

            // Result badge with dark outline and bold check, matching VCRFactory.
            g.FillEllipse(navy, 116, 116, 120, 120);
            g.FillEllipse(teal, 124, 124, 104, 104);
            check.StartCap = check.EndCap = LineCap.Round;
            check.LineJoin = LineJoin.Round;
            g.DrawLines(check, new[] { new PointF(150, 176), new PointF(169, 194), new PointF(204, 156) });
        }
        return bmp;
    }

    static byte[] Dib(Bitmap bmp)
    {
        int n = bmp.Width, maskStride = ((n + 31) / 32) * 4;
        using (var ms = new MemoryStream())
        using (var w = new BinaryWriter(ms))
        {
            w.Write(40); w.Write(n); w.Write(n * 2); w.Write((ushort)1); w.Write((ushort)32);
            w.Write(0); w.Write(n * n * 4 + maskStride * n); w.Write(0); w.Write(0); w.Write(0); w.Write(0);
            for (int y = n - 1; y >= 0; y--)
                for (int x = 0; x < n; x++)
                {
                    Color c = bmp.GetPixel(x, y);
                    w.Write(c.B); w.Write(c.G); w.Write(c.R); w.Write(c.A);
                }
            for (int y = n - 1; y >= 0; y--)
            {
                byte[] row = new byte[maskStride];
                for (int x = 0; x < n; x++)
                    if (bmp.GetPixel(x, y).A == 0) row[x / 8] |= (byte)(0x80 >> (x % 8));
                w.Write(row);
            }
            return ms.ToArray();
        }
    }

    public static void Generate(string dir)
    {
        int[] sizes = { 16, 20, 24, 32, 40, 48, 64, 128, 256 };
        byte[][] images = new byte[sizes.Length][];
        for (int i = 0; i < sizes.Length; i++)
            using (var bmp = Draw(sizes[i]))
            {
                if (sizes[i] == 256)
                {
                    using (var ms = new MemoryStream()) { bmp.Save(ms, ImageFormat.Png); images[i] = ms.ToArray(); }
                    bmp.Save(Path.Combine(dir, "VCRHexMerge.png"), ImageFormat.Png);
                }
                else images[i] = Dib(bmp);
            }
        using (var w = new BinaryWriter(File.Create(Path.Combine(dir, "VCRHexMerge.ico"))))
        {
            w.Write((ushort)0); w.Write((ushort)1); w.Write((ushort)sizes.Length);
            int offset = 6 + 16 * sizes.Length;
            for (int i = 0; i < sizes.Length; i++)
            {
                w.Write((byte)(sizes[i] % 256)); w.Write((byte)(sizes[i] % 256));
                w.Write((byte)0); w.Write((byte)0);
                w.Write((ushort)1); w.Write((ushort)32);
                w.Write(images[i].Length); w.Write(offset);
                offset += images[i].Length;
            }
            foreach (var image in images) w.Write(image);
        }
    }
}
'@
[VcrHexMergeIconGenerator]::Generate($PSScriptRoot)
