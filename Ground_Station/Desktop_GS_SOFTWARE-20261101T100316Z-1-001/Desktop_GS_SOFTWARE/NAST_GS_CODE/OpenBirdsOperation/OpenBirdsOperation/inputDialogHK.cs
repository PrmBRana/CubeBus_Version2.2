using OfficeOpenXml;
using OfficeOpenXml.Style;
using System;
using System.Collections.Generic;
using System.Data;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace OpenBirdsOperation
{
    public class HKDecodedPacket
    {
        public byte[] RawBytes { get; set; }
        public string RawHex { get; set; }
        public string HkType { get; set; } = "HK1";
        public bool IsHk2ImuOnly { get; set; }
        public string FlashSource { get; set; } = "FM-1";
        public string CallSign { get; set; }
        public string FullAx25Hex { get; set; }

        // ADC1 Voltages (V) & Temperatures (°C)
        public double BatV { get; set; }
        public double SolV { get; set; }
        public double BusV { get; set; }
        public double SP5V { get; set; }
        public double SP4V { get; set; }
        public double SP3V { get; set; }
        public double SP1V { get; set; }
        public double SP2V { get; set; }
        public double AntT { get; set; }
        public double BatT { get; set; }
        public double BPBT { get; set; }

        // Footer 1 (0x55AA or 0xAA55)
        public ushort Footer1 { get; set; }
        public bool Footer1Ok { get; set; }

        // ADC2 Currents (A) & Flags
        public double UnregI { get; set; }
        public double I3V3 { get; set; }
        public double I5V { get; set; }
        public double BatI { get; set; }
        public double SP1I { get; set; }
        public double SP2I { get; set; }
        public double SP3I { get; set; }
        public double SP4I { get; set; }
        public double SP5I { get; set; }
        public double BusI { get; set; }
        public short Flag1 { get; set; }
        public short Flag2 { get; set; }

        // IMU (raw packed: Gyro dps*100, Mag uT*10)
        public short GyroX { get; set; }
        public short GyroY { get; set; }
        public short GyroZ { get; set; }
        public short MagX { get; set; }
        public short MagY { get; set; }
        public short MagZ { get; set; }

        public double GyroXDps { get { return GyroX / 100.0; } }
        public double GyroYDps { get { return GyroY / 100.0; } }
        public double GyroZDps { get { return GyroZ / 100.0; } }
        public double MagXUt { get { return MagX / 10.0; } }
        public double MagYUt { get { return MagY / 10.0; } }
        public double MagZUt { get { return MagZ / 10.0; } }
        public double MagBUt
        {
            get
            {
                double x = MagXUt, y = MagYUt, z = MagZUt;
                return Math.Round(Math.Sqrt(x * x + y * y + z * z), 2);
            }
        }

        // Footer 2 (0x66BB or 0xBB66)
        public ushort Footer2 { get; set; }
        public bool Footer2Ok { get; set; }

        // Metadata
        public uint Seq { get; set; }
        public uint TimestampMs { get; set; }
        public uint TotalSent { get; set; }

        // CRC & End Footer (0xAACC or 0xCCAA)
        public ushort CRC16 { get; set; }
        public ushort EndFooter { get; set; }
        public bool EndFooterOk { get; set; }

        public bool IsAllValid
        {
            get { return IsHk2ImuOnly ? (Footer2Ok && EndFooterOk) : (Footer1Ok && Footer2Ok && EndFooterOk); }
        }
    }

    public partial class inputDialogHK : Form
    {
        public string savingHKRootPath;
        public string HKRootPath;
        public operationMain formMain;

        public string savingHKRawRootPath;
        public string HKRawRootPath;

        public DateTime dtAppStart = DateTime.UtcNow;

        private List<HKDecodedPacket> _lastDecodedPackets = new List<HKDecodedPacket>();

        public inputDialogHK()
        {
            InitializeComponent();
            operationMain.ApplyDecoderDialogTheme(this, operationMain.IsDarkThemeActive);
        }

        public void SyncHkLines(List<string> lines)
        {
            if (lines == null || lines.Count == 0) return;
            rTBox_hk_raw_data.Text = string.Join(Environment.NewLine, lines) + Environment.NewLine;
            button_ver_hk.Enabled = true;
            button_hk_parser_ok.Enabled = true;
            UpdateHkTitleSummary();
        }

        public void AppendLiveHkLine(string line)
        {
            if (string.IsNullOrWhiteSpace(line)) return;
            rTBox_hk_raw_data.AppendText(line + Environment.NewLine);
            rTBox_hk_raw_data.SelectionStart = rTBox_hk_raw_data.Text.Length;
            rTBox_hk_raw_data.ScrollToCaret();
            if (line.IndexOf("\"type\":\"NACK\"", StringComparison.OrdinalIgnoreCase) >= 0 ||
                line.IndexOf("[SATELLITE-NACK]", StringComparison.OrdinalIgnoreCase) >= 0)
            {
                this.Text = "House Keeping Data — REJECTED (NACK: Flash HK Empty / Null Data)";
                return;
            }
            button_ver_hk.Enabled = true;
            button_hk_parser_ok.Enabled = true;
            UpdateHkTitleSummary();
        }

        private void UpdateHkTitleSummary()
        {
            try
            {
                var pkts = ParseHKPackets(rTBox_hk_raw_data.Text);
                UpdateLiveHkDecodedBoxes(pkts);
                if (pkts.Count > 0)
                {
                    var latest = pkts[pkts.Count - 1];
                    int hk1Cnt = pkts.Count(x => !x.IsHk2ImuOnly);
                    int hk2Cnt = pkts.Count(x => x.IsHk2ImuOnly);
                    if (latest.IsHk2ImuOnly)
                    {
                        this.Text = $"House Keeping Data — HK1:{hk1Cnt} HK2:{hk2Cnt} | Latest HK2 Seq #{latest.Seq} | G={latest.GyroXDps:F2},{latest.GyroYDps:F2},{latest.GyroZDps:F2} dps | M={latest.MagXUt:F1},{latest.MagYUt:F1},{latest.MagZUt:F1} uT";
                    }
                    else
                    {
                        this.Text = $"House Keeping Data — HK1:{hk1Cnt} HK2:{hk2Cnt} | Latest HK1 Seq #{latest.Seq} | Bat={latest.BatV:F2}V Sol={latest.SolV:F2}V Bus={latest.BusV:F2}V Temp={latest.BatT:F1}°C";
                    }
                }
            }
            catch { }
        }

        private void UpdateLiveHkDecodedBoxes(List<HKDecodedPacket> pkts)
        {
            if (rTBox_hk1_decoded == null || rTBox_hk2_decoded == null) return;

            var sb1 = new StringBuilder();
            var sb2 = new StringBuilder();
            int hk1Idx = 0;
            int hk2Idx = 0;

            foreach (var p in pkts)
            {
                if (!p.IsHk2ImuOnly)
                {
                    hk1Idx++;
                    sb1.AppendLine($"[HK1 #{hk1Idx} | Seq={p.Seq} | t={p.TimestampMs}ms | {(p.IsAllValid ? "VALID" : "WARN")}]");
                    sb1.AppendLine($"  V: Bat={p.BatV:F2}V  Sol={p.SolV:F2}V  Bus={p.BusV:F2}V  SP1={p.SP1V:F2} SP2={p.SP2V:F2} SP3={p.SP3V:F2} SP4={p.SP4V:F2} SP5={p.SP5V:F2}");
                    sb1.AppendLine($"  T: Ant={p.AntT:F1}C  Bat={p.BatT:F1}C  BPB={p.BPBT:F1}C");
                    sb1.AppendLine($"  I: Unreg={p.UnregI:F2}A  3V3={p.I3V3:F2}A  5V={p.I5V:F2}A  Bat={p.BatI:F2}A  Bus={p.BusI:F2}A");
                    sb1.AppendLine($"  SP_I: {p.SP1I:F2}, {p.SP2I:F2}, {p.SP3I:F2}, {p.SP4I:F2}, {p.SP5I:F2} A | F1={p.Flag1} F2={p.Flag2}");
                    sb1.AppendLine($"  IMU: G=({p.GyroXDps:F2},{p.GyroYDps:F2},{p.GyroZDps:F2})dps  M=({p.MagXUt:F1},{p.MagYUt:F1},{p.MagZUt:F1})uT");
                }
                else
                {
                    hk2Idx++;
                    sb2.AppendLine($"[HK2 #{hk2Idx} | Seq={p.Seq} | t={p.TimestampMs}ms | {(p.IsAllValid ? "VALID" : "WARN")}]");
                    sb2.AppendLine($"  Gyro (dps): X={p.GyroXDps:F2}  Y={p.GyroYDps:F2}  Z={p.GyroZDps:F2}");
                    sb2.AppendLine($"  Mag  (uT) : X={p.MagXUt:F1}  Y={p.MagYUt:F1}  Z={p.MagZUt:F1}  |B|={p.MagBUt:F1}");
                }
            }

            string t1 = sb1.ToString();
            if (rTBox_hk1_decoded.Text != t1)
            {
                rTBox_hk1_decoded.Text = t1;
                rTBox_hk1_decoded.SelectionStart = rTBox_hk1_decoded.Text.Length;
                rTBox_hk1_decoded.ScrollToCaret();
            }

            string t2 = sb2.ToString();
            if (rTBox_hk2_decoded.Text != t2)
            {
                rTBox_hk2_decoded.Text = t2;
                rTBox_hk2_decoded.SelectionStart = rTBox_hk2_decoded.Text.Length;
                rTBox_hk2_decoded.ScrollToCaret();
            }
        }

        private void button_req_hk1_Click(object sender, EventArgs e)
        {
            if (formMain != null)
            {
                this.Text = "House Keeping Data — Requesting Live HK1 (1 Pkt)...";
                formMain.TransmitHkCommand(1);
            }
        }

        private void button_req_hk5_Click(object sender, EventArgs e)
        {
            if (formMain != null)
            {
                this.Text = "House Keeping Data — Requesting Stored HK (5 Pkts)...";
                formMain.TransmitHkCommand(5);
            }
        }

        private void inputDialogHK_Load(object sender, EventArgs e)
        {
            button_hk_parser_ok.Enabled = false;
            button_ver_hk.Enabled = false;
        }

        private void button_hk_cancel_Click(object sender, EventArgs e)
        {
            rTBox_hk_raw_data.Text = "";
            this.Close();
        }

        private void rTBox_hk_raw_data_TextChanged(object sender, EventArgs e)
        {
            if (string.IsNullOrWhiteSpace(rTBox_hk_raw_data.Text))
            {
                button_ver_hk.Enabled = false;
                button_hk_parser_ok.Enabled = false;
                if (rTBox_hk1_decoded != null) rTBox_hk1_decoded.Clear();
                if (rTBox_hk2_decoded != null) rTBox_hk2_decoded.Clear();
            }
            else
            {
                button_ver_hk.Enabled = true;
                button_hk_parser_ok.Enabled = true;
                UpdateHkTitleSummary();
            }
        }

        private void button_ver_hk_Click(object sender, EventArgs e)
        {
            try
            {
                string rawText = rTBox_hk_raw_data.Text;
                _lastDecodedPackets = ParseHKPackets(rawText);

                if (_lastDecodedPackets.Count == 0)
                {
                    MessageBox.Show(
                        "No 128-byte Slipper2Sat HK packets could be identified.\n\n" +
                        "Please verify input contains 128 bytes (256 hex characters) per packet with footers AA55/BB66.",
                        "HK Packet Verification Failed",
                        MessageBoxButtons.OK,
                        MessageBoxIcon.Warning
                    );
                    button_hk_parser_ok.Enabled = false;
                    return;
                }

                int validCount = _lastDecodedPackets.Count(p => p.IsAllValid);
                int hk1Count = _lastDecodedPackets.Count(p => !p.IsHk2ImuOnly);
                int hk2Count = _lastDecodedPackets.Count(p => p.IsHk2ImuOnly);
                HKDecodedPacket first = _lastDecodedPackets[0];

                string sampleInfo = first.IsHk2ImuOnly
                    ? $"Sample Packet #1 [HK2 IMU] (Seq #{first.Seq}):\n" +
                      $"  IMU Gyro: [{first.GyroXDps:F2}, {first.GyroYDps:F2}, {first.GyroZDps:F2}] dps\n" +
                      $"  IMU Mag : [{first.MagXUt:F1}, {first.MagYUt:F1}, {first.MagZUt:F1}] uT (|B|={first.MagBUt:F1} uT)\n"
                    : $"Sample Packet #1 [HK1] (Seq #{first.Seq}):\n" +
                      $"  Bat Voltage: {first.BatV:F2} V | Sol Voltage: {first.SolV:F2} V | Bus: {first.BusV:F2} V\n" +
                      $"  Antenna Temp: {first.AntT:F1} °C | Bat Temp: {first.BatT:F1} °C | BPB: {first.BPBT:F1} °C\n" +
                      $"  Currents: 3V3={first.I3V3:F2} A, 5V={first.I5V:F2} A, Bat={first.BatI:F2} A\n" +
                      $"  IMU Gyro: [{first.GyroXDps:F2}, {first.GyroYDps:F2}, {first.GyroZDps:F2}] dps\n" +
                      $"  IMU Mag : [{first.MagXUt:F1}, {first.MagYUt:F1}, {first.MagZUt:F1}] uT\n";

                string summary = $"Found {_lastDecodedPackets.Count} packet(s): HK1={hk1Count}, HK2={hk2Count} ({validCount} valid).\n\n" +
                                 sampleInfo +
                                 $"  Footers: F1={first.Footer1:X4} ({(first.Footer1Ok ? "OK" : "N/A")}), " +
                                 $"F2={first.Footer2:X4} ({(first.Footer2Ok ? "OK" : "MISMATCH")}), " +
                                 $"End={first.EndFooter:X4} ({(first.EndFooterOk ? "OK" : "MISMATCH")})\n\n" +
                                 "Click 'Save HK' to export HK1 & HK2 decoded telemetry tables to Excel.";

                MessageBox.Show(
                    summary,
                    "HK Verification Result",
                    MessageBoxButtons.OK,
                    validCount > 0 ? MessageBoxIcon.Information : MessageBoxIcon.Warning
                );

                button_hk_parser_ok.Enabled = true;
            }
            catch (Exception ex)
            {
                MessageBox.Show(
                    $"Error verifying HK data:\n{ex.Message}",
                    "Verification Error",
                    MessageBoxButtons.OK,
                    MessageBoxIcon.Error
                );
            }
        }

        private void button_hk_parser_ok_Click(object sender, EventArgs e)
        {
            try
            {
                string rawText = rTBox_hk_raw_data.Text;
                _lastDecodedPackets = ParseHKPackets(rawText);

                if (_lastDecodedPackets.Count == 0)
                {
                    MessageBox.Show(
                        "No valid HK packets found to save. Please paste raw hex telemetry (128 bytes).",
                        "Save Failed",
                        MessageBoxButtons.OK,
                        MessageBoxIcon.Warning
                    );
                    return;
                }

                savingHKRootPath = operationMain.ResolveStorageDir("HK_DETAILS");

                DateTime dt = DateTime.UtcNow;
                string time = dt.ToString("yyyyMMdd_HHmmss");
                string fileName = time + "_HK_Data.xlsx";
                string absolutePath = Path.Combine(savingHKRootPath, fileName);

                saveToExcel(_lastDecodedPackets, absolutePath, this);
            }
            catch (Exception ex)
            {
                MessageBox.Show(
                    $"HK Operation Failed:\n{ex.Message}",
                    "Export Error",
                    MessageBoxButtons.OK,
                    MessageBoxIcon.Error
                );
            }
        }

        public static List<HKDecodedPacket> ParseHKPackets(string text)
        {
            var packets = new List<HKDecodedPacket>();
            if (string.IsNullOrWhiteSpace(text)) return packets;

            // Check if JSON containing hex was pasted
            var jsonHexMatches = Regex.Matches(text, "\"hex\"\\s*:\\s*\"([0-9a-fA-F]+)\"");
            if (jsonHexMatches.Count > 0)
            {
                foreach (Match m in jsonHexMatches)
                {
                    string hx = m.Groups[1].Value;
                    if (hx.Length >= 256)
                    {
                        var pkt = DecodeSingleHKPayload(StringToByteArray(hx.Substring(0, 256)));
                        if (pkt != null) packets.Add(pkt);
                    }
                }
                if (packets.Count > 0) return packets;
            }

            // Extract all hex bytes from the text (both 2-char space-separated tokens and continuous hex strings)
            var hexTokens = Regex.Matches(text, @"\b[0-9a-fA-F]{2,}\b");
            var byteList = new List<byte>();
            foreach (Match m in hexTokens)
            {
                string val = m.Value;
                if (val.Length == 2)
                {
                    byteList.Add(Convert.ToByte(val, 16));
                }
                else if (val.Length >= 16 && val.Length % 2 == 0)
                {
                    for (int k = 0; k < val.Length; k += 2)
                    {
                        byteList.Add(Convert.ToByte(val.Substring(k, 2), 16));
                    }
                }
            }

            byte[] allBytes = byteList.ToArray();

            // Try to align on footers 0x55 0xAA (or 0xAA 0x55) at offset 32..33
            int idx = 0;
            while (idx <= allBytes.Length - 128)
            {
                // Check if this window looks like an HK packet
                bool f1Ok = (allBytes[idx + 32] == 0x55 && allBytes[idx + 33] == 0xAA) ||
                            (allBytes[idx + 32] == 0xAA && allBytes[idx + 33] == 0x55);
                bool f2Ok = (allBytes[idx + 70] == 0x66 && allBytes[idx + 71] == 0xBB) ||
                            (allBytes[idx + 70] == 0xBB && allBytes[idx + 71] == 0x66);

                if (f1Ok || f2Ok || (allBytes.Length - idx == 128))
                {
                    byte[] slice = new byte[128];
                    Array.Copy(allBytes, idx, slice, 0, 128);
                    var pkt = DecodeSingleHKPayload(slice);
                    if (pkt != null)
                    {
                        packets.Add(pkt);
                        idx += 128;
                        continue;
                    }
                }
                idx++;
            }

            // Fallback: If no packets found via footer scan, but we have multiple of 128 bytes
            if (packets.Count == 0 && allBytes.Length >= 128)
            {
                for (int i = 0; i + 128 <= allBytes.Length; i += 128)
                {
                    byte[] slice = new byte[128];
                    Array.Copy(allBytes, i, slice, 0, 128);
                    var pkt = DecodeSingleHKPayload(slice);
                    if (pkt != null) packets.Add(pkt);
                }
            }

            return packets;
        }

        public static HKDecodedPacket DecodeSingleHKPayload(byte[] raw)
        {
            if (raw == null || raw.Length < 128) return null;

            // Reject null/blank flash reads (all 0x00 or all 0xFF)
            bool allZero = true;
            bool allFf = true;
            for (int b = 0; b < 128; b++)
            {
                if (raw[b] != 0x00) allZero = false;
                if (raw[b] != 0xFF) allFf = false;
                if (!allZero && !allFf) break;
            }
            if (allZero || allFf) return null;

            var pkt = new HKDecodedPacket();
            pkt.RawBytes = raw;
            pkt.RawHex = BitConverter.ToString(raw).Replace("-", " ");

            // Footer 1 at bytes 32..33 (0x55AA or 0xAA55)
            pkt.Footer1 = BitConverter.ToUInt16(raw, 32);
            pkt.Footer1Ok = (pkt.Footer1 == 0xAA55 || pkt.Footer1 == 0x55AA ||
                             (raw[32] == 0x55 && raw[33] == 0xAA) ||
                             (raw[32] == 0xAA && raw[33] == 0x55));

            // Footer 2 at bytes 70..71 (0x66BB or 0xBB66)
            pkt.Footer2 = BitConverter.ToUInt16(raw, 70);
            pkt.Footer2Ok = (pkt.Footer2 == 0xBB66 || pkt.Footer2 == 0x66BB ||
                             (raw[70] == 0x66 && raw[71] == 0xBB) ||
                             (raw[70] == 0xBB && raw[71] == 0x66));

            if (!pkt.Footer1Ok && pkt.Footer2Ok)
            {
                // HK2 (/mnt/hk2/imu.bin): Gyro (dps*100) + Mag (uT*10) packed at bytes 0..11
                pkt.IsHk2ImuOnly = true;
                pkt.HkType = "HK2";
                pkt.GyroX = BitConverter.ToInt16(raw, 0);
                pkt.GyroY = BitConverter.ToInt16(raw, 2);
                pkt.GyroZ = BitConverter.ToInt16(raw, 4);
                pkt.MagX = BitConverter.ToInt16(raw, 6);
                pkt.MagY = BitConverter.ToInt16(raw, 8);
                pkt.MagZ = BitConverter.ToInt16(raw, 10);
            }
            else
            {
                pkt.IsHk2ImuOnly = false;
                pkt.HkType = "HK1";

                // ADC1 (16 x int16 little-endian, bytes 0..31)
                short[] adc1 = new short[16];
                for (int i = 0; i < 16; i++)
                {
                    adc1[i] = BitConverter.ToInt16(raw, i * 2);
                }
                pkt.BatV = adc1[0] / 100.0;
                pkt.SolV = adc1[1] / 100.0;
                pkt.BusV = adc1[2] / 100.0;
                pkt.SP5V = adc1[3] / 100.0;
                pkt.SP4V = adc1[4] / 100.0;
                pkt.SP3V = adc1[5] / 100.0;
                pkt.SP1V = adc1[6] / 100.0;
                pkt.SP2V = adc1[7] / 100.0;
                pkt.AntT = adc1[8] / 100.0;
                pkt.BatT = adc1[9] / 100.0;
                pkt.BPBT = adc1[10] / 100.0;

                // ADC2 (12 x int16 little-endian, bytes 34..57)
                short[] adc2 = new short[12];
                for (int i = 0; i < 12; i++)
                {
                    adc2[i] = BitConverter.ToInt16(raw, 34 + i * 2);
                }
                pkt.UnregI = adc2[0] / 100.0;
                pkt.I3V3 = adc2[1] / 100.0;
                pkt.I5V = adc2[2] / 100.0;
                pkt.BatI = adc2[3] / 100.0;
                pkt.SP1I = adc2[4] / 100.0;
                pkt.SP2I = adc2[5] / 100.0;
                pkt.SP3I = adc2[6] / 100.0;
                pkt.SP4I = adc2[7] / 100.0;
                pkt.SP5I = adc2[8] / 100.0;
                pkt.BusI = adc2[9] / 100.0;
                pkt.Flag1 = adc2[10];
                pkt.Flag2 = adc2[11];

                // IMU (6 x int16 little-endian, bytes 58..69)
                pkt.GyroX = BitConverter.ToInt16(raw, 58);
                pkt.GyroY = BitConverter.ToInt16(raw, 60);
                pkt.GyroZ = BitConverter.ToInt16(raw, 62);
                pkt.MagX = BitConverter.ToInt16(raw, 64);
                pkt.MagY = BitConverter.ToInt16(raw, 66);
                pkt.MagZ = BitConverter.ToInt16(raw, 68);
            }

            // Metadata at bytes 72..83
            pkt.Seq = BitConverter.ToUInt32(raw, 72);
            pkt.TimestampMs = BitConverter.ToUInt32(raw, 76);
            pkt.TotalSent = BitConverter.ToUInt32(raw, 80);

            // CRC16 & End Footer at bytes 124..127
            pkt.CRC16 = BitConverter.ToUInt16(raw, 124);
            pkt.EndFooter = BitConverter.ToUInt16(raw, 126);
            pkt.EndFooterOk = (pkt.EndFooter == 0xAACC || pkt.EndFooter == 0xCCAA ||
                               (raw[126] == 0xAA && raw[127] == 0xCC) ||
                               (raw[126] == 0xCC && raw[127] == 0xAA));

            return pkt;
        }

        private static byte[] StringToByteArray(string hex)
        {
            hex = hex.Replace(" ", "").Replace("\r", "").Replace("\n", "");
            int numberChars = hex.Length;
            byte[] bytes = new byte[numberChars / 2];
            for (int i = 0; i < numberChars; i += 2)
                bytes[i / 2] = Convert.ToByte(hex.Substring(i, 2), 16);
            return bytes;
        }

        static void saveToExcel(List<HKDecodedPacket> packets, string absolutePath, Form form)
        {
            ExcelPackage.LicenseContext = OfficeOpenXml.LicenseContext.NonCommercial;

            var records = new List<HkTelemetryRecord>();
            DateTime now = DateTime.UtcNow;
            uint? prevSeq = null;
            for (int i = 0; i < packets.Count; i++)
            {
                var p = packets[i];
                uint? expected = prevSeq.HasValue ? (uint?)(prevSeq.Value + 1) : null;
                int lostBefore = 0;
                string lossStatus = "OK";
                if (prevSeq.HasValue)
                {
                    if (p.Seq == prevSeq.Value) lossStatus = "DUPLICATE";
                    else if (p.Seq > prevSeq.Value + 1 && (p.Seq - prevSeq.Value - 1) < 100000)
                    {
                        lostBefore = (int)(p.Seq - prevSeq.Value - 1);
                        lossStatus = $"LOST {lostBefore} PKT(S)";
                    }
                    else if (p.Seq < prevSeq.Value) lossStatus = "OUT_OF_ORDER";
                }
                prevSeq = p.Seq;
                records.Add(new HkTelemetryRecord
                {
                    Index = i + 1,
                    TimestampUtc = now,
                    ElapsedSec = i,
                    Packet = p,
                    ExpectedSeq = expected,
                    LostBefore = lostBefore,
                    LossStatus = lossStatus
                });
            }

            var lossStats = GsExcelLogger.ComputeHkLossStats(records);
            GsExcelLogger.WriteHkExcel(absolutePath, records, lossStats);

            DialogResult dr = MessageBox.Show(
                $"Housekeeping Telemetry saved successfully to:\n{absolutePath}\n\n" +
                $"Packets Received: {lossStats.ReceivedTotal} (Unique Seq: {lossStats.UniqueReceived})\n" +
                $"Lost Packets: {lossStats.MissingCount} ({lossStats.LossPercent:F2}%)\n" +
                $"Missing Seq #: {lossStats.MissingList}\n\n" +
                "Click 'OK' to open Excel preview.",
                "Save Complete",
                MessageBoxButtons.OKCancel,
                MessageBoxIcon.Information
            );

            if (dr == DialogResult.OK)
            {
                try
                {
                    Process.Start(new ProcessStartInfo
                    {
                        FileName = absolutePath,
                        UseShellExecute = true
                    });
                }
                catch (Exception ex)
                {
                    MessageBox.Show($"Could not open file automatically: {ex.Message}");
                }
            }
        }

        static void insert_border_to_excel(ExcelWorksheet worksheet_all)
        {
            if (worksheet_all.Dimension == null) return;
            int lastRow = worksheet_all.Dimension.End.Row;
            int lastColumn = worksheet_all.Dimension.End.Column;

            var range = worksheet_all.Cells[1, 1, lastRow, lastColumn];
            range.Style.Border.Top.Style = ExcelBorderStyle.Thin;
            range.Style.Border.Left.Style = ExcelBorderStyle.Thin;
            range.Style.Border.Right.Style = ExcelBorderStyle.Thin;
            range.Style.Border.Bottom.Style = ExcelBorderStyle.Thin;
        }

        private void button_open_Click(object sender, EventArgs e)
        {
            rTBox_hk_raw_data.Text = "";
            using (OpenFileDialog ofd = new OpenFileDialog())
            {
                ofd.Filter = "Text / Log / Excel Files|*.txt;*.log;*.csv;*.xlsx;*.xlsm|All Files|*.*";
                if (ofd.ShowDialog() == DialogResult.OK)
                {
                    string filePath = ofd.FileName;
                    if (filePath.EndsWith(".xlsx", StringComparison.OrdinalIgnoreCase) ||
                        filePath.EndsWith(".xlsm", StringComparison.OrdinalIgnoreCase))
                    {
                        ReadExcelFile(filePath);
                    }
                    else
                    {
                        try
                        {
                            rTBox_hk_raw_data.Text = File.ReadAllText(filePath);
                            button_hk_parser_ok.Enabled = true;
                            button_ver_hk.Enabled = true;
                        }
                        catch (Exception ex)
                        {
                            MessageBox.Show($"Error reading text file: {ex.Message}");
                        }
                    }
                }
            }
        }

        private void ReadExcelFile(string filePath)
        {
            if (!File.Exists(filePath)) return;
            try
            {
                ExcelPackage.LicenseContext = OfficeOpenXml.LicenseContext.NonCommercial;
                using (var package = new ExcelPackage(new FileInfo(filePath)))
                {
                    var worksheet = package.Workbook.Worksheets[0];
                    if (worksheet.Dimension == null) return;
                    int totalRows = worksheet.Dimension.End.Row;

                    // Look for Raw Hex column or column 35 / column 4
                    int hexCol = 35;
                    for (int c = 1; c <= worksheet.Dimension.End.Column; c++)
                    {
                        string header = worksheet.Cells[1, c].Text;
                        if (header.IndexOf("Raw", StringComparison.OrdinalIgnoreCase) >= 0 ||
                            header.IndexOf("Hex", StringComparison.OrdinalIgnoreCase) >= 0)
                        {
                            hexCol = c;
                            break;
                        }
                    }

                    for (int r = 2; r <= totalRows; r++)
                    {
                        string val = worksheet.Cells[r, hexCol].Text;
                        if (!string.IsNullOrWhiteSpace(val))
                        {
                            rTBox_hk_raw_data.AppendText(val + Environment.NewLine);
                        }
                    }
                    button_hk_parser_ok.Enabled = true;
                    button_ver_hk.Enabled = true;
                }
            }
            catch (Exception ex)
            {
                MessageBox.Show($"Error reading Excel file: {ex.Message}", "File Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }
    }
}
