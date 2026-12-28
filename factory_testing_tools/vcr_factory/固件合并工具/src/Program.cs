using System;
using System.Globalization;
using System.IO;
using System.Text;
using System.Windows.Forms;

namespace VcrHexMerge
{
    internal static class Program
    {
        [STAThread]
        private static int Main(string[] args)
        {
            if (args.Length > 0 && string.Equals(args[0], "--self-test", StringComparison.OrdinalIgnoreCase))
            {
                string logPath = args.Length > 1 ? args[1] : null;
                return HexMerger.RunSelfTests(logPath);
            }

            if (args.Length > 0 && string.Equals(args[0], "--merge", StringComparison.OrdinalIgnoreCase))
            {
                string logPath = null;
                string binPath = null;
                for (int i = 4; i + 1 < args.Length; i++)
                {
                    if (string.Equals(args[i], "--log", StringComparison.OrdinalIgnoreCase))
                        logPath = args[i + 1];
                    else if (string.Equals(args[i], "--bin", StringComparison.OrdinalIgnoreCase))
                        binPath = args[i + 1];
                }

                if (args.Length < 4)
                {
                    WriteLog(logPath, "ERROR 用法：--merge <boot.hex> <app.hex> <output.hex> [--bin <output.bin>] [--log <logfile>]"
                        + Environment.NewLine);
                    return 2;
                }

                try
                {
                    if (string.IsNullOrEmpty(binPath)) binPath = Path.ChangeExtension(args[3], ".bin");
                    MergeResult result = HexMerger.MergeFiles(args[1], args[2], args[3], binPath);
                    WriteLog(logPath, "OK merged="
                        + result.MergedDataBytes.ToString(CultureInfo.InvariantCulture)
                        + " segments=" + result.SegmentCount.ToString(CultureInfo.InvariantCulture)
                        + " sha256=" + result.Sha256
                        + " bin=" + result.BinOutputPath
                        + " bin_bytes=" + result.BinFileLength.ToString(CultureInfo.InvariantCulture)
                        + " bin_sha256=" + result.BinSha256 + Environment.NewLine);
                    return 0;
                }
                catch (Exception ex)
                {
                    WriteLog(logPath, "ERROR " + ex.Message + Environment.NewLine);
                    return 2;
                }
            }

            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new MainForm());
            return 0;
        }

        private static void WriteLog(string path, string text)
        {
            if (string.IsNullOrEmpty(path)) return;
            try
            {
                File.WriteAllText(path, text, new UTF8Encoding(false));
            }
            catch
            {
            }
        }
    }
}
