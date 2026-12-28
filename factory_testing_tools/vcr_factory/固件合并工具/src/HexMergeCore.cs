using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Security.Cryptography;
using System.Text;

namespace VcrHexMerge
{
    public static class FlashLayout
    {
        public const uint BootStart = 0x01000000u;
        public const uint BootEnd = 0x01004000u;
        public const uint AppStart = 0x01004000u;
        public const uint AppEnd = 0x0103B000u;
    }

    public sealed class MergeException : Exception
    {
        public MergeException(string message) : base(message) { }
    }

    public sealed class AddressSegment
    {
        public uint Start { get; private set; }
        public uint End { get; private set; }
        public int Length { get { return (int)(End - Start + 1u); } }

        public AddressSegment(uint start, uint end)
        {
            Start = start;
            End = end;
        }
    }

    public sealed class HexImage
    {
        public Dictionary<uint, byte> Data { get; private set; }
        public uint MinAddress { get; private set; }
        public uint MaxAddress { get; private set; }
        public int ByteCount { get { return Data.Count; } }

        public HexImage(Dictionary<uint, byte> data)
        {
            Data = data;
            uint min = uint.MaxValue;
            uint max = 0;
            bool any = false;
            foreach (uint address in data.Keys)
            {
                if (!any || address < min) min = address;
                if (!any || address > max) max = address;
                any = true;
            }
            MinAddress = any ? min : 0u;
            MaxAddress = any ? max : 0u;
        }
    }

    public sealed class MergeResult
    {
        public HexImage Boot { get; set; }
        public HexImage App { get; set; }
        public string OutputPath { get; set; }
        public long OutputFileLength { get; set; }
        public string Sha256 { get; set; }
        public string BinOutputPath { get; set; }
        public long BinFileLength { get; set; }
        public string BinSha256 { get; set; }
        public uint BinStartAddress { get; set; }
        public uint BinEndAddress { get; set; }
        public int MergedDataBytes { get; set; }
        public int SegmentCount { get; set; }
        public List<AddressSegment> Segments { get; set; }
    }

    public static class HexMerger
    {
        public static string FormatRange(uint start, uint end)
        {
            return "0x" + start.ToString("X8", CultureInfo.InvariantCulture)
                 + " ~ 0x" + end.ToString("X8", CultureInfo.InvariantCulture);
        }

        public static HexImage ReadHexFile(string path)
        {
            if (string.IsNullOrEmpty(path)) throw new MergeException("未指定 HEX 文件路径。");
            if (!File.Exists(path)) throw new MergeException("文件不存在：" + path);

            string text;
            try
            {
                text = File.ReadAllText(path, Encoding.UTF8);
            }
            catch (Exception ex)
            {
                throw new MergeException("无法读取文件：" + path + "（" + ex.Message + "）");
            }

            Dictionary<uint, byte> data = new Dictionary<uint, byte>();
            uint upper = 0;
            bool eofSeen = false;
            string[] lines = text.Split(new char[] { '\r', '\n' }, StringSplitOptions.None);

            for (int index = 0; index < lines.Length; index++)
            {
                string line = lines[index].Trim();
                if (index == 0) line = line.TrimStart('\uFEFF').Trim();
                if (line.Length == 0) continue;

                string where = "（第 " + (index + 1).ToString(CultureInfo.InvariantCulture) + " 行）";
                if (line[0] != ':') throw new MergeException("不是有效的 Intel HEX 记录" + where + "。");
                if (line.Length < 11 || ((line.Length - 1) % 2) != 0)
                    throw new MergeException("Intel HEX 记录长度错误" + where + "。");

                int totalBytes = (line.Length - 1) / 2;
                if (totalBytes < 5) throw new MergeException("Intel HEX 记录过短" + where + "。");
                byte[] record = new byte[totalBytes];
                for (int i = 0; i < totalBytes; i++)
                {
                    int hi = HexValue(line[1 + i * 2], where);
                    int lo = HexValue(line[2 + i * 2], where);
                    record[i] = (byte)((hi << 4) | lo);
                }

                int count = record[0];
                if (totalBytes != count + 5)
                    throw new MergeException("Intel HEX 记录长度与字节数不符" + where + "。");

                int sum = 0;
                for (int i = 0; i < totalBytes; i++) sum += record[i];
                if ((sum & 0xFF) != 0) throw new MergeException("Intel HEX 校验和错误" + where + "。");

                int offset = (record[1] << 8) | record[2];
                int type = record[3];

                if (type == 0x00)
                {
                    for (int i = 0; i < count; i++)
                    {
                        ulong full = (ulong)upper + (ulong)offset + (ulong)i;
                        if (full > 0xFFFFFFFFUL)
                            throw new MergeException("Intel HEX 地址超出 32 位范围" + where + "。");
                        uint address = (uint)full;
                        if (data.ContainsKey(address))
                            throw new MergeException("HEX 文件中存在重复地址 0x"
                                + address.ToString("X8", CultureInfo.InvariantCulture) + where + "。");
                        data.Add(address, record[4 + i]);
                    }
                }
                else if (type == 0x01)
                {
                    if (count != 0) throw new MergeException("Intel HEX EOF 记录长度错误" + where + "。");
                    eofSeen = true;
                    break;
                }
                else if (type == 0x02)
                {
                    if (count != 2) throw new MergeException("Intel HEX 扩展段地址记录长度错误" + where + "。");
                    uint segment = (uint)((record[4] << 8) | record[5]);
                    upper = segment << 4;
                }
                else if (type == 0x04)
                {
                    if (count != 2) throw new MergeException("Intel HEX 扩展线性地址记录长度错误" + where + "。");
                    uint high = (uint)((record[4] << 8) | record[5]);
                    upper = high << 16;
                }
                else if (type == 0x03 || type == 0x05)
                {
                    if (count != 4) throw new MergeException("Intel HEX 起始地址记录长度错误" + where + "。");
                }
                else
                {
                    throw new MergeException("不支持的 Intel HEX 记录类型 0x"
                        + type.ToString("X2", CultureInfo.InvariantCulture) + where + "。");
                }
            }

            if (!eofSeen) throw new MergeException("HEX 文件缺少结束记录（EOF）。");
            if (data.Count == 0) throw new MergeException("HEX 文件中没有数据记录。");
            return new HexImage(data);
        }

        public static void ValidateBootImage(HexImage image)
        {
            if (image == null) throw new MergeException("Bootloader 镜像为空。");
            if (image.MinAddress != FlashLayout.BootStart)
            {
                if (image.MinAddress >= FlashLayout.AppStart && image.MaxAddress < FlashLayout.AppEnd)
                    throw new MergeException("这份文件位于 APP1 区（0x01004000 起），不是 Bootloader，请检查两个文件是否选反。");
                throw new MergeException("Bootloader 起始地址应为 0x01000000，当前起始地址为 0x"
                    + image.MinAddress.ToString("X8", CultureInfo.InvariantCulture) + "。");
            }
            if (image.MaxAddress >= FlashLayout.BootEnd)
                throw new MergeException("Bootloader 超出 16KB 分区上限 0x01003FFF（当前结束于 0x"
                    + image.MaxAddress.ToString("X8", CultureInfo.InvariantCulture) + "）。");
        }

        public static void ValidateAppImage(HexImage image)
        {
            if (image == null) throw new MergeException("APP1 镜像为空。");
            if (image.MinAddress != FlashLayout.AppStart)
            {
                if (image.MinAddress >= FlashLayout.BootStart && image.MaxAddress < FlashLayout.BootEnd)
                    throw new MergeException("这份文件位于 Bootloader 区（0x01000000 起），不是 APP1，请检查两个文件是否选反。");
                if (image.MinAddress == FlashLayout.BootStart)
                    throw new MergeException("APP1 起始地址应为 0x01004000，当前起始地址为 0x01000000。"
                        + "请确认选择的是 220K 布局的 ble.hex，而不是 0x01000000 起始的独立镜像。");
                throw new MergeException("APP1 起始地址应为 0x01004000，当前起始地址为 0x"
                    + image.MinAddress.ToString("X8", CultureInfo.InvariantCulture) + "。");
            }
            if (image.MaxAddress >= FlashLayout.AppEnd)
                throw new MergeException("APP1 超出 220KB 分区上限 0x0103AFFF（当前结束于 0x"
                    + image.MaxAddress.ToString("X8", CultureInfo.InvariantCulture) + "）。");
        }

        public static string ExtractAppVersion(HexImage image)
        {
            if (image == null || image.Data.Count == 0) return null;

            int length = checked((int)(image.MaxAddress - image.MinAddress + 1u));
            byte[] buffer = new byte[length];
            for (int i = 0; i < buffer.Length; i++) buffer[i] = 0xFF;
            foreach (KeyValuePair<uint, byte> item in image.Data)
                buffer[(int)(item.Key - image.MinAddress)] = item.Value;

            // 优先识别构建 usr1 文档时使用的 "fw:XXXXXXXX\n" 模板。
            for (int i = 0; i + 12 <= buffer.Length; i++)
            {
                if (buffer[i] != (byte)'f' || buffer[i + 1] != (byte)'w' || buffer[i + 2] != (byte)':')
                    continue;
                if (buffer[i + 11] != (byte)'\n') continue;
                bool digits = true;
                for (int j = 0; j < 8; j++)
                {
                    if (!IsAsciiDigit(buffer[i + 3 + j])) { digits = false; break; }
                }
                if (digits)
                {
                    char[] chars = new char[8];
                    for (int j = 0; j < 8; j++) chars[j] = (char)buffer[i + 3 + j];
                    return new string(chars);
                }
            }

            // 兜底：查找出现次数最多的独立 8 位数字串。
            Dictionary<string, int> counts = new Dictionary<string, int>();
            int index = 0;
            while (index < buffer.Length)
            {
                if (!IsAsciiDigit(buffer[index]))
                {
                    index++;
                    continue;
                }
                int start = index;
                while (index < buffer.Length && IsAsciiDigit(buffer[index])) index++;
                int tokenLength = index - start;
                if (tokenLength == 8)
                {
                    char[] chars = new char[8];
                    for (int j = 0; j < 8; j++) chars[j] = (char)buffer[start + j];
                    string token = new string(chars);
                    int count;
                    counts.TryGetValue(token, out count);
                    counts[token] = count + 1;
                }
            }

            string best = null;
            int bestCount = 0;
            foreach (KeyValuePair<string, int> item in counts)
            {
                if (item.Value > bestCount)
                {
                    best = item.Key;
                    bestCount = item.Value;
                }
            }
            return best;
        }

        private static bool IsAsciiDigit(byte value)
        {
            return value >= (byte)'0' && value <= (byte)'9';
        }

        public static MergeResult MergeFiles(string bootPath, string appPath, string outputPath)
        {
            return MergeFiles(bootPath, appPath, outputPath, null);
        }

        public static MergeResult MergeFiles(string bootPath, string appPath, string outputPath, string binPath)
        {
            if (string.IsNullOrEmpty(outputPath)) throw new MergeException("未指定输出文件路径。");

            HexImage boot = ReadHexFile(bootPath);
            HexImage app = ReadHexFile(appPath);
            ValidateBootImage(boot);
            ValidateAppImage(app);

            string fullOutput = Path.GetFullPath(outputPath);
            if (PathsEqual(fullOutput, bootPath) || PathsEqual(fullOutput, appPath))
                throw new MergeException("输出文件不能覆盖输入文件，请更换输出路径。");
            if (Directory.Exists(fullOutput))
                throw new MergeException("输出路径是一个文件夹，请指定 HEX 文件名。");

            bool generateBin = !string.IsNullOrEmpty(binPath);
            string fullBin = generateBin ? Path.GetFullPath(binPath) : null;
            if (generateBin)
            {
                if (PathsEqual(fullOutput, fullBin))
                    throw new MergeException("HEX 与 BIN 的输出路径不能相同，请分别指定 .hex 和 .bin 文件。");
                if (PathsEqual(fullBin, bootPath) || PathsEqual(fullBin, appPath))
                    throw new MergeException("BIN 输出文件不能覆盖输入文件，请更换输出路径。");
                if (Directory.Exists(fullBin))
                    throw new MergeException("BIN 输出路径是一个文件夹，请指定 BIN 文件名。");
            }

            Dictionary<uint, byte> merged = new Dictionary<uint, byte>(boot.Data.Count + app.Data.Count);
            foreach (KeyValuePair<uint, byte> item in boot.Data) merged.Add(item.Key, item.Value);
            foreach (KeyValuePair<uint, byte> item in app.Data)
            {
                if (merged.ContainsKey(item.Key))
                    throw new MergeException("Bootloader 与 APP1 地址重叠：0x"
                        + item.Key.ToString("X8", CultureInfo.InvariantCulture) + "。");
                merged.Add(item.Key, item.Value);
            }

            byte[] binImage = null;
            uint binStart = 0u;
            uint binEnd = 0u;
            if (generateBin) binImage = BuildBinaryImage(merged, out binStart, out binEnd);

            try
            {
                WriteHexFile(merged, fullOutput);
            }
            catch (MergeException)
            {
                throw;
            }
            catch (Exception ex)
            {
                throw new MergeException("无法写入输出文件：" + ex.Message);
            }

            HexImage check = ReadHexFile(fullOutput);
            if (check.Data.Count != merged.Count)
                throw new MergeException("合并后回读校验失败：数据长度不一致。");
            foreach (KeyValuePair<uint, byte> item in merged)
            {
                byte value;
                if (!check.Data.TryGetValue(item.Key, out value) || value != item.Value)
                    throw new MergeException("合并后回读校验失败：地址 0x"
                        + item.Key.ToString("X8", CultureInfo.InvariantCulture) + " 内容不一致。");
            }

            if (generateBin)
            {
                try
                {
                    WriteBinaryFile(binImage, fullBin);
                }
                catch (MergeException)
                {
                    throw;
                }
                catch (Exception ex)
                {
                    throw new MergeException("无法写入 BIN 输出文件：" + ex.Message);
                }
                byte[] checkBin = File.ReadAllBytes(fullBin);
                if (checkBin.Length != binImage.Length)
                    throw new MergeException("合并后 BIN 回读校验失败：文件长度不一致。");
                for (int i = 0; i < binImage.Length; i++)
                {
                    if (checkBin[i] != binImage[i])
                        throw new MergeException("合并后 BIN 回读校验失败：偏移 0x"
                            + i.ToString("X8", CultureInfo.InvariantCulture) + " 内容不一致。");
                }
            }

            MergeResult result = new MergeResult();
            result.Boot = boot;
            result.App = app;
            result.OutputPath = fullOutput;
            result.MergedDataBytes = merged.Count;
            result.Segments = GetSegments(merged);
            result.SegmentCount = result.Segments.Count;
            result.OutputFileLength = new FileInfo(fullOutput).Length;
            result.Sha256 = ComputeSha256(fullOutput);
            if (generateBin)
            {
                result.BinOutputPath = fullBin;
                result.BinFileLength = new FileInfo(fullBin).Length;
                result.BinSha256 = ComputeSha256(fullBin);
                result.BinStartAddress = binStart;
                result.BinEndAddress = binEnd;
            }
            return result;
        }

        // BIN 从 0x01000000 连续排到最后一个有效字节，空隙按 Flash 擦除值 0xFF 填充。
        public static byte[] BuildBinaryImage(Dictionary<uint, byte> data, out uint startAddress, out uint endAddress)
        {
            if (data == null || data.Count == 0) throw new MergeException("没有可生成 BIN 的数据。");
            startAddress = FlashLayout.BootStart;
            endAddress = startAddress;
            foreach (uint address in data.Keys)
            {
                if (address < startAddress)
                    throw new MergeException("地址 0x" + address.ToString("X8", CultureInfo.InvariantCulture)
                        + " 低于 BIN 起始地址 0x01000000。");
                if (address > endAddress) endAddress = address;
            }
            ulong length = (ulong)endAddress - (ulong)startAddress + 1UL;
            if (length > (ulong)Int32.MaxValue) throw new MergeException("BIN 镜像过大。");
            byte[] image = new byte[(int)length];
            for (int i = 0; i < image.Length; i++) image[i] = 0xFF;
            foreach (KeyValuePair<uint, byte> item in data)
                image[(int)(item.Key - startAddress)] = item.Value;
            return image;
        }

        public static List<AddressSegment> GetSegments(Dictionary<uint, byte> data)
        {
            List<uint> addresses = new List<uint>(data.Keys);
            addresses.Sort();
            List<AddressSegment> segments = new List<AddressSegment>();
            if (addresses.Count == 0) return segments;

            uint start = addresses[0];
            uint previous = addresses[0];
            for (int i = 1; i < addresses.Count; i++)
            {
                if (addresses[i] != previous + 1u)
                {
                    segments.Add(new AddressSegment(start, previous));
                    start = addresses[i];
                }
                previous = addresses[i];
            }
            segments.Add(new AddressSegment(start, previous));
            return segments;
        }

        internal static void WriteHexFile(Dictionary<uint, byte> data, string path)
        {
            List<string> lines = BuildHexLines(data);
            string text = string.Join("\r\n", lines.ToArray()) + "\r\n";
            string fullPath = Path.GetFullPath(path);
            string directory = Path.GetDirectoryName(fullPath);
            if (string.IsNullOrEmpty(directory)) directory = ".";
            if (!Directory.Exists(directory)) Directory.CreateDirectory(directory);

            string temp = Path.Combine(directory, Path.GetFileName(fullPath) + "."
                + Guid.NewGuid().ToString("N") + ".tmp");
            try
            {
                File.WriteAllText(temp, text, new UTF8Encoding(false));
                if (File.Exists(fullPath)) File.Replace(temp, fullPath, null);
                else File.Move(temp, fullPath);
            }
            finally
            {
                if (File.Exists(temp))
                {
                    try { File.Delete(temp); } catch { }
                }
            }
        }

        internal static void WriteBinaryFile(byte[] data, string path)
        {
            string fullPath = Path.GetFullPath(path);
            string directory = Path.GetDirectoryName(fullPath);
            if (string.IsNullOrEmpty(directory)) directory = ".";
            if (!Directory.Exists(directory)) Directory.CreateDirectory(directory);

            string temp = Path.Combine(directory, Path.GetFileName(fullPath) + "."
                + Guid.NewGuid().ToString("N") + ".tmp");
            try
            {
                File.WriteAllBytes(temp, data);
                if (File.Exists(fullPath)) File.Replace(temp, fullPath, null);
                else File.Move(temp, fullPath);
            }
            finally
            {
                if (File.Exists(temp))
                {
                    try { File.Delete(temp); } catch { }
                }
            }
        }

        internal static List<string> BuildHexLines(Dictionary<uint, byte> data)
        {
            List<uint> addresses = new List<uint>(data.Keys);
            addresses.Sort();
            List<string> lines = new List<string>();
            int currentUpper = -1;
            int index = 0;

            while (index < addresses.Count)
            {
                uint start = addresses[index];
                int highWord = (int)(start >> 16);
                if (highWord != currentUpper)
                {
                    byte[] upperBytes = new byte[]
                    {
                        (byte)((highWord >> 8) & 0xFF),
                        (byte)(highWord & 0xFF)
                    };
                    lines.Add(BuildRecord(0x04, 0, upperBytes));
                    currentUpper = highWord;
                }

                List<byte> chunk = new List<byte>();
                int next = index;
                while (next < addresses.Count && chunk.Count < 16)
                {
                    ulong expected = (ulong)start + (ulong)chunk.Count;
                    if ((ulong)addresses[next] != expected) break;
                    if ((int)(addresses[next] >> 16) != highWord) break;
                    chunk.Add(data[addresses[next]]);
                    next++;
                }
                lines.Add(BuildRecord(0x00, (int)(start & 0xFFFFu), chunk.ToArray()));
                index = next;
            }

            lines.Add(":00000001FF");
            return lines;
        }

        internal static string BuildRecord(int type, int address16, byte[] data)
        {
            int length = data.Length;
            byte[] record = new byte[length + 5];
            record[0] = (byte)length;
            record[1] = (byte)((address16 >> 8) & 0xFF);
            record[2] = (byte)(address16 & 0xFF);
            record[3] = (byte)type;
            Array.Copy(data, 0, record, 4, length);
            int sum = 0;
            for (int i = 0; i < record.Length - 1; i++) sum += record[i];
            record[record.Length - 1] = (byte)((-sum) & 0xFF);

            StringBuilder builder = new StringBuilder(record.Length * 2 + 1);
            builder.Append(':');
            for (int i = 0; i < record.Length; i++)
                builder.Append(record[i].ToString("X2", CultureInfo.InvariantCulture));
            return builder.ToString();
        }

        public static string ComputeSha256(string path)
        {
            using (SHA256 sha = SHA256.Create())
            using (FileStream stream = File.OpenRead(path))
            {
                byte[] hash = sha.ComputeHash(stream);
                StringBuilder builder = new StringBuilder(hash.Length * 2);
                for (int i = 0; i < hash.Length; i++)
                    builder.Append(hash[i].ToString("x2", CultureInfo.InvariantCulture));
                return builder.ToString();
            }
        }

        private static bool PathsEqual(string first, string second)
        {
            try
            {
                if (string.IsNullOrEmpty(first) || string.IsNullOrEmpty(second)) return false;
                return string.Equals(Path.GetFullPath(first), Path.GetFullPath(second),
                    StringComparison.OrdinalIgnoreCase);
            }
            catch
            {
                return false;
            }
        }

        private static int HexValue(char ch, string where)
        {
            if (ch >= '0' && ch <= '9') return ch - '0';
            if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
            if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
            throw new MergeException("Intel HEX 记录包含非法字符" + where + "。");
        }

        public static int RunSelfTests(string logPath)
        {
            List<string> log = new List<string>();
            string directory = Path.Combine(Path.GetTempPath(),
                "vcr_hex_merge_selftest_" + Guid.NewGuid().ToString("N"));
            int passed = 0;
            int failed = 0;

            Action<string, Action> run = delegate(string name, Action test)
            {
                try
                {
                    test();
                    passed++;
                    log.Add("PASS " + name);
                }
                catch (Exception ex)
                {
                    failed++;
                    log.Add("FAIL " + name + ": " + ex.Message);
                }
            };

            try
            {
                Directory.CreateDirectory(directory);
                Dictionary<uint, byte> bootData = new Dictionary<uint, byte>();
                for (int i = 0; i < 16; i++) bootData.Add(0x01000000u + (uint)i, (byte)i);
                Dictionary<uint, byte> appData = new Dictionary<uint, byte>();
                for (int i = 0; i < 32; i++) appData.Add(0x01004000u + (uint)i, (byte)(0xA0 + (i & 0x0F)));

                string bootPath = Path.Combine(directory, "boot.hex");
                string appPath = Path.Combine(directory, "ble.hex");
                string outPath = Path.Combine(directory, "merged.hex");
                WriteHexFile(bootData, bootPath);
                WriteHexFile(appData, appPath);

                run("valid merge", delegate
                {
                    MergeResult result = MergeFiles(bootPath, appPath, outPath);
                    if (result.MergedDataBytes != 48) throw new Exception("wrong data byte count");
                    if (result.SegmentCount != 2) throw new Exception("wrong segment count");
                    if (!File.Exists(result.OutputPath)) throw new Exception("output file missing");
                    if (result.Sha256.Length != 64) throw new Exception("bad sha256");
                    HexImage back = ReadHexFile(outPath);
                    if (back.ByteCount != 48) throw new Exception("readback byte count mismatch");
                    string first = File.ReadAllLines(outPath)[0];
                    if (first != ":020000040100F9") throw new Exception("unexpected first record: " + first);
                });

                run("paired BIN output", delegate
                {
                    string pairHex = Path.Combine(directory, "paired.hex");
                    string pairBin = Path.Combine(directory, "paired.bin");
                    MergeResult result = MergeFiles(bootPath, appPath, pairHex, pairBin);
                    byte[] image = File.ReadAllBytes(pairBin);
                    if (image.Length != 0x4020 || result.BinFileLength != image.Length)
                        throw new Exception("wrong BIN length: " + image.Length);
                    if (result.BinStartAddress != 0x01000000u || result.BinEndAddress != 0x0100401Fu)
                        throw new Exception("wrong BIN address range");
                    if (!string.Equals(result.BinOutputPath, Path.GetFullPath(pairBin), StringComparison.OrdinalIgnoreCase))
                        throw new Exception("wrong BIN output path");
                    if (result.BinSha256 != ComputeSha256(pairBin) || result.Sha256 != ComputeSha256(pairHex))
                        throw new Exception("wrong output SHA256");
                    if (result.BinSha256.Length != 64 || result.MergedDataBytes != 48)
                        throw new Exception("missing BIN SHA256 or wrong data count");
                    for (int i = 0; i < 16; i++)
                        if (image[i] != (byte)i) throw new Exception("boot byte mismatch at " + i);
                    for (int i = 16; i < 0x4000; i++)
                        if (image[i] != 0xFF) throw new Exception("gap is not 0xFF at " + i);
                    for (int i = 0; i < 32; i++)
                        if (image[0x4000 + i] != (byte)(0xA0 + (i & 0x0F)))
                            throw new Exception("app byte mismatch at " + i);
                });

                run("BIN path conflicts", delegate
                {
                    string pairHex = Path.Combine(directory, "conflict.hex");
                    ExpectError(delegate { MergeFiles(bootPath, appPath, pairHex, pairHex); }, "不能相同");
                    ExpectError(delegate { MergeFiles(bootPath, appPath, pairHex, bootPath); }, "BIN 输出文件不能覆盖输入文件");
                    ExpectError(delegate { MergeFiles(bootPath, appPath, pairHex, appPath); }, "BIN 输出文件不能覆盖输入文件");
                });

                run("checksum error", delegate
                {
                    string corrupt = Path.Combine(directory, "corrupt.hex");
                    string[] lines = File.ReadAllLines(bootPath);
                    for (int i = 0; i < lines.Length; i++)
                    {
                        if (lines[i].StartsWith(":10000000", StringComparison.Ordinal))
                        {
                            char last = lines[i][lines[i].Length - 1];
                            lines[i] = lines[i].Substring(0, lines[i].Length - 1) + (last == '0' ? '1' : '0');
                            break;
                        }
                    }
                    File.WriteAllLines(corrupt, lines, new UTF8Encoding(false));
                    ExpectError(delegate { ReadHexFile(corrupt); }, "校验和");
                });

                run("boot out of range", delegate
                {
                    string path = Path.Combine(directory, "boot_bad.hex");
                    Dictionary<uint, byte> data = new Dictionary<uint, byte>();
                    data.Add(0x01000000u, 1);
                    data.Add(0x01004000u, 2);
                    WriteHexFile(data, path);
                    ExpectError(delegate { ValidateBootImage(ReadHexFile(path)); }, "超出 16KB");
                });

                run("app in boot area", delegate
                {
                    string path = Path.Combine(directory, "app_in_boot.hex");
                    WriteHexFile(bootData, path);
                    ExpectError(delegate { ValidateAppImage(ReadHexFile(path)); }, "位于 Bootloader 区");
                });

                run("app out of range", delegate
                {
                    string path = Path.Combine(directory, "app_bad.hex");
                    Dictionary<uint, byte> data = new Dictionary<uint, byte>();
                    data.Add(0x01004000u, 1);
                    data.Add(0x0103B000u, 2);
                    WriteHexFile(data, path);
                    ExpectError(delegate { ValidateAppImage(ReadHexFile(path)); }, "超出 220KB");
                });

                run("duplicate address", delegate
                {
                    string path = Path.Combine(directory, "dup.hex");
                    string text = BuildRecord(0x00, 0, new byte[4]) + "\r\n"
                        + BuildRecord(0x00, 0, new byte[4]) + "\r\n:00000001FF\r\n";
                    File.WriteAllText(path, text, new UTF8Encoding(false));
                    ExpectError(delegate { ReadHexFile(path); }, "重复地址");
                });

                run("output must not overwrite input", delegate
                {
                    ExpectError(delegate { MergeFiles(bootPath, appPath, bootPath); }, "不能覆盖输入文件");
                });

                run("wrong app start address", delegate
                {
                    string path = Path.Combine(directory, "app_wrong_start.hex");
                    Dictionary<uint, byte> data = new Dictionary<uint, byte>();
                    data.Add(0x01036000u, 1);
                    WriteHexFile(data, path);
                    ExpectError(delegate { ValidateAppImage(ReadHexFile(path)); }, "起始地址应为 0x01004000");
                });

                run("extract app version", delegate
                {
                    byte[] marker = Encoding.ASCII.GetBytes("fw:03090000\n");
                    Dictionary<uint, byte> data = new Dictionary<uint, byte>();
                    for (int i = 0; i < marker.Length; i++) data.Add(0x01005000u + (uint)i, marker[i]);
                    string version = ExtractAppVersion(new HexImage(data));
                    if (version != "03090000") throw new Exception("unexpected version: " + (version ?? "<null>"));
                });
            }
            catch (Exception ex)
            {
                failed++;
                log.Add("FAIL unexpected: " + ex.GetType().Name + ": " + ex.Message);
            }
            finally
            {
                try { if (Directory.Exists(directory)) Directory.Delete(directory, true); } catch { }
            }

            log.Add("passed=" + passed.ToString(CultureInfo.InvariantCulture)
                + ", failed=" + failed.ToString(CultureInfo.InvariantCulture));
            if (!string.IsNullOrEmpty(logPath))
            {
                try { File.WriteAllLines(logPath, log.ToArray(), new UTF8Encoding(false)); }
                catch { }
            }
            return failed == 0 ? 0 : 1;
        }

        private static void ExpectError(Action action, string expectedText)
        {
            try
            {
                action();
            }
            catch (Exception ex)
            {
                if (ex.Message.IndexOf(expectedText, StringComparison.Ordinal) < 0)
                    throw new Exception("expected error containing '" + expectedText + "', got '" + ex.Message + "'");
                return;
            }
            throw new Exception("expected error containing '" + expectedText + "', but no error was thrown");
        }
    }
}
