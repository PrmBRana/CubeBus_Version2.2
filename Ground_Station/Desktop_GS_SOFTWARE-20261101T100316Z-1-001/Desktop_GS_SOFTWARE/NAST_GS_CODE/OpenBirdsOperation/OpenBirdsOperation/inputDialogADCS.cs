using OfficeOpenXml;
using OfficeOpenXml.Style;
using System;
using System.Data;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace OpenBirdsOperation
{
    public partial class inputDialogADCS : Form
    {
        public string savingADCSRootPath;
        public string ADCSRootPath;

        public DateTime dtAppStart = DateTime.UtcNow;

        private readonly System.Text.StringBuilder _liveHexStream = new System.Text.StringBuilder();
        private bool _liveHeaderFound = false;
        private int _liveCaptureCount = 0;
        private int _liveSampleCount = 0;
        private int _lastPkt = 0;
        private int _totalPkts = 0;
        private readonly System.Collections.Generic.HashSet<int> _rxPkts = new System.Collections.Generic.HashSet<int>();
        private RichTextBox rTBox_adcs_live_decoded;
        private Label lbl_adcs_live_status;

        public inputDialogADCS()
        {
            InitializeComponent();
            operationMain.ApplyDecoderDialogTheme(this, operationMain.IsDarkThemeActive);
            InitLiveDecodeUi();
        }

        private void InitLiveDecodeUi()
        {
            this.ClientSize = new System.Drawing.Size(Math.Max(this.ClientSize.Width, 680), 460);
            rTBox_adsc_raw_data.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;
            rTBox_adsc_raw_data.Width = this.ClientSize.Width - 18;
            rTBox_adsc_raw_data.Height = 110;

            lbl_adcs_live_status = new Label
            {
                Text = "Live Decoded ADCS Gyro (SPI4 PE4) & Mag (SPI1 PA4) — waiting for 'ADCS' (41 44 43 53)...",
                Location = new System.Drawing.Point(9, rTBox_adsc_raw_data.Bottom + 8),
                Size = new System.Drawing.Size(this.ClientSize.Width - 18, 20),
                Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right,
                Font = new System.Drawing.Font("Segoe UI", 9F, System.Drawing.FontStyle.Bold)
            };

            rTBox_adcs_live_decoded = new RichTextBox
            {
                Location = new System.Drawing.Point(9, lbl_adcs_live_status.Bottom + 4),
                Size = new System.Drawing.Size(this.ClientSize.Width - 18, this.ClientSize.Height - (lbl_adcs_live_status.Bottom + 56)),
                Anchor = AnchorStyles.Top | AnchorStyles.Bottom | AnchorStyles.Left | AnchorStyles.Right,
                ReadOnly = true,
                Font = new System.Drawing.Font("Consolas", 9.5F, System.Drawing.FontStyle.Regular),
                BackColor = System.Drawing.Color.FromArgb(18, 24, 34),
                ForeColor = System.Drawing.Color.FromArgb(147, 197, 253)
            };

            btn_verify_adcs.Location = new System.Drawing.Point(this.ClientSize.Width - 210, this.ClientSize.Height - 40);
            btn_verify_adcs.Anchor = AnchorStyles.Bottom | AnchorStyles.Right;
            button_cancel_adcs.Location = new System.Drawing.Point(this.ClientSize.Width - 105, this.ClientSize.Height - 40);
            button_cancel_adcs.Anchor = AnchorStyles.Bottom | AnchorStyles.Right;

            this.Controls.Add(lbl_adcs_live_status);
            this.Controls.Add(rTBox_adcs_live_decoded);
        }

        private static short ReadInt16BE(string hex, int charOffset)
        {
            ushort val = Convert.ToUInt16(hex.Substring(charOffset, 4), 16);
            return unchecked((short)val);
        }

        private static int ReadInt32BE(string hex, int charOffset)
        {
            uint val = Convert.ToUInt32(hex.Substring(charOffset, 8), 16);
            return unchecked((int)val);
        }

        private static string ExtractCleanHex(string line)
        {
            if (string.IsNullOrWhiteSpace(line)) return string.Empty;
            string s = line;
            int idx = s.IndexOf("[FLASH-HEX]", StringComparison.OrdinalIgnoreCase);
            if (idx >= 0) s = s.Substring(idx + "[FLASH-HEX]".Length);
            return Regex.Replace(s, @"[^0-9a-fA-F]", "").ToUpperInvariant();
        }

        private void UpdateLiveStatusLabel()
        {
            string pktInfo = (_totalPkts > 0)
                ? $"Pkt #{_lastPkt}/{_totalPkts} (Rx: {_rxPkts.Count}/{_totalPkts}) | "
                : "";
            if (_liveHeaderFound)
                lbl_adcs_live_status.Text = $"{pktInfo}Capture #{_liveCaptureCount + 1} Active | Total Samples: {_liveSampleCount} (waiting for FF D9...)";
            else if (_liveCaptureCount > 0)
                lbl_adcs_live_status.Text = $"{pktInfo}ADCS Complete: {_liveCaptureCount} capture(s), {_liveSampleCount} samples (listening for next ADCS...)";
            else
                lbl_adcs_live_status.Text = $"{pktInfo}Waiting for ADCS header (41 44 43 53)...";
        }

        public void AppendLiveAdcsLine(string line)
        {
            if (this.IsDisposed) return;
            if (this.InvokeRequired)
            {
                try { this.BeginInvoke(new Action<string>(AppendLiveAdcsLine), line); } catch { }
                return;
            }

            if (line.IndexOf("\"type\":\"FLASH\"", StringComparison.OrdinalIgnoreCase) >= 0)
            {
                Match mp = Regex.Match(line, "\"pkt\"\\s*:\\s*(\\d+)");
                Match mt = Regex.Match(line, "\"total\"\\s*:\\s*(\\d+)");
                if (mp.Success && mt.Success &&
                    int.TryParse(mp.Groups[1].Value, out int pn) &&
                    int.TryParse(mt.Groups[1].Value, out int tn))
                {
                    if (pn == 1 || tn != _totalPkts) _rxPkts.Clear();
                    _lastPkt = pn;
                    _totalPkts = tn;
                    _rxPkts.Add(pn);
                    UpdateLiveStatusLabel();
                }
                return;
            }

            string hex = ExtractCleanHex(line);
            if (string.IsNullOrEmpty(hex)) return;

            if (rTBox_adsc_raw_data.TextLength > 0) rTBox_adsc_raw_data.AppendText(Environment.NewLine);
            rTBox_adsc_raw_data.AppendText(InsertSpacesAfterEveryTwoBytes(hex));
            rTBox_adsc_raw_data.SelectionStart = rTBox_adsc_raw_data.TextLength;
            rTBox_adsc_raw_data.ScrollToCaret();

            _liveHexStream.Append(hex);
            DecodeBufferedAdcsSamples();
        }

        private void DecodeBufferedAdcsSamples()
        {
            // Multi-capture stream: ("ADCS" 41444353 + N x 24-byte samples + 5x "FFD9" + optional 128B zero-pad) x K
            while (true)
            {
                string buf = _liveHexStream.ToString();
                if (!_liveHeaderFound)
                {
                    int hdrIdx = buf.IndexOf("41444353", StringComparison.Ordinal);
                    if (hdrIdx < 0)
                    {
                        if (_liveHexStream.Length > 6) _liveHexStream.Remove(0, _liveHexStream.Length - 6);
                        break;
                    }
                    _liveHexStream.Remove(0, hdrIdx + 8);
                    _liveHeaderFound = true;
                    string hdrMsg = $"=== ADCS CAPTURE #{_liveCaptureCount + 1} HEADER: 41 44 43 53 ('ADCS') — Live Decoding 1 Hz Samples ===\r\n";
                    rTBox_adcs_live_decoded.AppendText(hdrMsg);
                    UpdateLiveStatusLabel();
                    Console.Write(hdrMsg);
                    continue;
                }

                if (buf.Length >= 4 && buf.StartsWith("FFD9", StringComparison.Ordinal))
                {
                    while (_liveHexStream.Length >= 4 && _liveHexStream.ToString(0, 4) == "FFD9")
                    {
                        _liveHexStream.Remove(0, 4);
                    }
                    _liveHeaderFound = false;
                    _liveCaptureCount++;
                    string ftrMsg = $"=== ADCS CAPTURE #{_liveCaptureCount} FOOTER: FF D9 | Cumulative Total: {_liveSampleCount} sample(s) ===\r\n";
                    rTBox_adcs_live_decoded.AppendText(ftrMsg);
                    rTBox_adcs_live_decoded.SelectionStart = rTBox_adcs_live_decoded.TextLength;
                    rTBox_adcs_live_decoded.ScrollToCaret();
                    UpdateLiveStatusLabel();
                    Console.Write(ftrMsg);
                    continue;
                }

                if (buf.Length < 48) break;

                string sHex = buf.Substring(0, 48);
                _liveHexStream.Remove(0, 48);
                _liveSampleCount++;

                ushort seq = Convert.ToUInt16(sHex.Substring(0, 4), 16);
                double gx = ReadInt16BE(sHex, 4) / 100.0;
                double gy = ReadInt16BE(sHex, 8) / 100.0;
                double gz = ReadInt16BE(sHex, 12) / 100.0;
                double mx = ReadInt16BE(sHex, 16) / 100.0;
                double my = ReadInt16BE(sHex, 20) / 100.0;
                double mz = ReadInt16BE(sHex, 24) / 100.0;
                double mtq1Ut = ReadInt32BE(sHex, 28) / 100.0;
                double mtq2Ut = ReadInt32BE(sHex, 36) / 100.0;
                byte mtq1Pct = Convert.ToByte(sHex.Substring(44, 2), 16);
                byte mtq2Pct = Convert.ToByte(sHex.Substring(46, 2), 16);
                double mb = Math.Sqrt(mx * mx + my * my + mz * mz);

                string lineOut = $"#{seq,2} | G={gx,6:F2},{gy,6:F2},{gz,6:F2} dps | M={mx,6:F2},{my,6:F2},{mz,6:F2} uT (|B|={mb,5:F2}) | MTQ1={mtq1Pct}%({mtq1Ut:F2} uT) MTQ2={mtq2Pct}%({mtq2Ut:F2} uT)\r\n";
                rTBox_adcs_live_decoded.AppendText(lineOut);
                rTBox_adcs_live_decoded.SelectionStart = rTBox_adcs_live_decoded.TextLength;
                rTBox_adcs_live_decoded.ScrollToCaret();
                UpdateLiveStatusLabel();
                Console.Write("[ADCS LIVE] " + lineOut);
            }
        }

        private void button_cancel_adcs_Click(object sender, EventArgs e)
        {
            rTBox_adsc_raw_data.Text = "";
            this.Close();
        }

        static string InsertSpacesAfterEveryTwoBytes(string input)
        {
            var sb = new System.Text.StringBuilder();

            // Split the input into separate lines, preserving the newline characters
            var lines = input.Split(new[] { '\n' }, StringSplitOptions.None);

            foreach (var line in lines)
            {
                // Remove all spaces and other whitespace characters from each line
                var cleanedLine = new string(line.Where(c => !char.IsWhiteSpace(c)).ToArray());

                // Insert spaces after every two bytes in the cleaned line
                for (int i = 0; i < cleanedLine.Length; i += 2)
                {
                    // Append two characters followed by a space
                    sb.Append(cleanedLine.Substring(i, Math.Min(2, cleanedLine.Length - i)) + " ");
                }

                // Add a newline to separate each formatted line
                sb.AppendLine();
            }

            // Return the formatted result with spaces between every two bytes and newlines preserved
            return sb.ToString().TrimEnd();  // Remove any trailing newline that might remain
        }

        private void btn_verify_adcs_Click(object sender, EventArgs e)
        {
            try
            {
                string rawADCSRx = string.Join("", rTBox_adsc_raw_data.Lines.Select(l => ExtractCleanHex(l)));

                // Multi-capture binary ADCS stream: (41444353 + N*48 hex chars + 5x FFD9 + optional 128B zero-pad) x K
                var samples = new System.Collections.Generic.List<string>();
                int capturesDecoded = 0;
                int scanPos = 0;
                while (scanPos < rawADCSRx.Length)
                {
                    int adcsStart = rawADCSRx.IndexOf("41444353", scanPos, StringComparison.Ordinal);
                    if (adcsStart < 0) break;
                    int pos = adcsStart + 8;
                    bool gotSample = false;
                    while (pos + 4 <= rawADCSRx.Length)
                    {
                        if (string.CompareOrdinal(rawADCSRx, pos, "FFD9", 0, 4) == 0)
                        {
                            while (pos + 4 <= rawADCSRx.Length && string.CompareOrdinal(rawADCSRx, pos, "FFD9", 0, 4) == 0)
                            {
                                pos += 4;
                            }
                            break;
                        }
                        if (pos + 48 > rawADCSRx.Length) break;
                        samples.Add(rawADCSRx.Substring(pos, 48));
                        pos += 48;
                        gotSample = true;
                    }
                    if (gotSample) capturesDecoded++;
                    scanPos = pos;
                }
                if (samples.Count > 0)
                {
                    if (true)
                    {
                        savingADCSRootPath = operationMain.ResolveStorageDir("ADCS_DETAILS");
                        string pathXlsx = Path.Combine(savingADCSRootPath, DateTime.UtcNow.ToString("yyyyMMdd_HHmmss") + "_ADCS_Data_Verification.xlsx");
                        DateTime now = DateTime.UtcNow;
                        var sampleRecords = new System.Collections.Generic.List<AdcsSampleRecord>();
                        ushort? prevSeq = null;
                        for (int si = 0; si < samples.Count; si++)
                        {
                            string sh = samples[si];
                            ushort sq = Convert.ToUInt16(sh.Substring(0, 4), 16);
                            int gap = (prevSeq.HasValue && sq > prevSeq.Value + 1 && (sq - prevSeq.Value) < 10000) ? (sq - prevSeq.Value - 1) : 0;
                            prevSeq = sq;
                            double gx = ReadInt16BE(sh, 4) / 100.0;
                            double gy = ReadInt16BE(sh, 8) / 100.0;
                            double gz = ReadInt16BE(sh, 12) / 100.0;
                            double mx = ReadInt16BE(sh, 16) / 100.0;
                            double my = ReadInt16BE(sh, 20) / 100.0;
                            double mz = ReadInt16BE(sh, 24) / 100.0;
                            double mtq1Ut = ReadInt32BE(sh, 28) / 100.0;
                            double mtq2Ut = ReadInt32BE(sh, 36) / 100.0;
                            byte mtq1Pct = Convert.ToByte(sh.Substring(44, 2), 16);
                            byte mtq2Pct = Convert.ToByte(sh.Substring(46, 2), 16);
                            sampleRecords.Add(new AdcsSampleRecord
                            {
                                SampleIndex = si + 1,
                                TimestampUtc = now,
                                ElapsedSec = si,
                                Seq = sq,
                                SeqGapLost = gap,
                                GyroX = gx,
                                GyroY = gy,
                                GyroZ = gz,
                                MagX = mx,
                                MagY = my,
                                MagZ = mz,
                                MagB = Math.Round(Math.Sqrt(mx * mx + my * my + mz * mz), 4),
                                Mtq1Ut = mtq1Ut,
                                Mtq1Duty = mtq1Pct,
                                Mtq2Ut = mtq2Ut,
                                Mtq2Duty = mtq2Pct,
                                RawHex = InsertSpacesAfterEveryTwoBytes(sh)
                            });
                        }

                        var pktLoss = GsExcelLogger.ComputeIndexedLossStats("ADCS_Flash_Packets", _rxPkts, _totalPkts > 0 ? new[] { _totalPkts } : new int[0]);
                        var sampleLoss = GsExcelLogger.ComputeAdcsSampleLossStats(sampleRecords);
                        GsExcelLogger.WriteAdcsExcel(pathXlsx, sampleRecords, new System.Collections.Generic.List<FlashChunkRecord>(), pktLoss, sampleLoss);

                        DialogResult dr = MessageBox.Show(
                            $"Decoded {sampleRecords.Count} ADCS sample(s) across {capturesDecoded} capture(s).\n" +
                            $"Sample Seq Loss: {sampleLoss.MissingCount} ({sampleLoss.LossPercent:F2}%) | Missing: {sampleLoss.MissingList}\n" +
                            $"Saved to: {pathXlsx}\n\nOpen Excel file?",
                            "ADCS Excel Export Complete",
                            MessageBoxButtons.YesNo,
                            MessageBoxIcon.Information);
                        if (dr == DialogResult.Yes)
                        {
                            try { Process.Start(new ProcessStartInfo { FileName = pathXlsx, UseShellExecute = true }); } catch { }
                        }
                        return;
                    }
                }

                string sequenceToExclude = "404040404040E0729C64A692406103F0";

                string result;

                // Loop to handle all occurrences of sequenceToExclude
                result = RemoveAndSeparateSequences(rawADCSRx, sequenceToExclude);

                Console.WriteLine(result);

                savingADCSRootPath = operationMain.ResolveStorageDir("ADCS_DETAILS");

                string rawRxData = result;

                DateTime dt = DateTime.UtcNow;
                string time = dt.ToString("yyyyMMdd_HHmmss");
                string folderPath = savingADCSRootPath;
                string fileName;
                string absolutePath;

                fileName = time + "_ADCS_Data_Verification.xlsx";
                absolutePath = System.IO.Path.Combine(folderPath, fileName);
                saveToExcel(result, absolutePath, this);
            }
            catch (Exception ex)
            {
                MessageBox.Show(
                       $"ADCS Operation Invalid \n {ex.Message}",
                       "Please input valid raw data",
                       MessageBoxButtons.OK,
                       MessageBoxIcon.Warning
                );
            }
        }

        static string RemoveAndSeparateSequences(string input, string sequenceToExclude)
        {
            bool firstOccurrence = true;

            // Replace occurrences of the sequence with a delimiter (space) after the first occurrence
            string result = Regex.Replace(input, sequenceToExclude, match =>
            {
                if (firstOccurrence)
                {
                    firstOccurrence = false;
                    return "";  // Return the sequence without a space for the first occurrence
                }
                else
                {
                    return "\n";  // Add space after subsequent occurrences
                }
            });

            return result.Trim(); // Remove any leading/trailing spaces that might remain
        }

        static void saveToExcel(string result, string absolutePath, Form form)
        {
            // Set the license context to NonCommercial or Commercial based on your use case
            ExcelPackage.LicenseContext = OfficeOpenXml.LicenseContext.NonCommercial;  // or LicenseContext.Commercial for commercial use

            if (!File.Exists(absolutePath))
            {
                // Create a new Excel file if it doesn't exist
                using (var package = new ExcelPackage(new FileInfo(absolutePath)))
                {
                    // Add a worksheet to the package
                    var worksheet = package.Workbook.Worksheets.Add("Data");

                    // Add headers to the first row
                    worksheet.Cells[1, 1].Value = "Packet Type";     // Column A: Packet Type
                    worksheet.Cells[1, 2].Value = "Packet Number";   // Column B: Packet Number
                    worksheet.Cells[1, 3].Value = "Count Packet";   // Column C: count packet
                    worksheet.Cells[1, 4].Value = "Raw Data";        // Column D: Raw Data

                    worksheet.Columns[1].AutoFit();
                    worksheet.Columns[2].AutoFit();
                    worksheet.Columns[3].AutoFit();

                    // Make the first row bold
                    worksheet.Row(1).Style.Font.Bold = true;

                    // Split the result into parts based on spaces (subsequent sequences)
                    var sequences = result.Split(new[] { '\n' }, StringSplitOptions.RemoveEmptyEntries);

                    int rowIndex = 2; // Starting row in Excel (row 1)
                    foreach (var sequence in sequences)
                    {
                        if (sequence.Length >= 2)
                        {
                            // Write the first byte to column A
                            worksheet.Cells[rowIndex, 1].Value = sequence.Substring(0, 2);

                            // Write the second byte to column B
                            worksheet.Cells[rowIndex, 2].Value = sequence.Substring(2, 2);

                            worksheet.Cells[rowIndex, 3].Formula = $"=IF(ISBLANK(B{rowIndex}),\"\", IFERROR(HEX2DEC(B{rowIndex}), \"ERROR\"))";

                            // Write the remaining bytes to column C (Raw Data) with spaces after every two bytes
                            string rawData = sequence.Length > 4 ? sequence.Substring(4) : "";
                            worksheet.Cells[rowIndex, 4].Value = InsertSpacesAfterEveryTwoBytes(rawData);

                            rowIndex++; // Move to the next row
                        }
                    }

                    int lastRow = worksheet.Dimension.End.Row;
                    int lastColumn = worksheet.Dimension.End.Column;

                    // Define the dynamic range based on data
                    var range = worksheet.Cells[1, 1, lastRow, lastColumn];

                    // Apply borders dynamically to the range containing data
                    range.Style.Border.Top.Style = ExcelBorderStyle.Thin;
                    range.Style.Border.Left.Style = ExcelBorderStyle.Thin;
                    range.Style.Border.Right.Style = ExcelBorderStyle.Thin;
                    range.Style.Border.Bottom.Style = ExcelBorderStyle.Thin;

                    // Optionally, set the color of the borders
                    range.Style.Border.Top.Color.SetColor(System.Drawing.Color.Black);
                    range.Style.Border.Left.Color.SetColor(System.Drawing.Color.Black);
                    range.Style.Border.Right.Color.SetColor(System.Drawing.Color.Black);
                    range.Style.Border.Bottom.Color.SetColor(System.Drawing.Color.Black);

                    // Save the Excel file
                    package.Save();

                    form.Close();

                    DialogResult dialog_result = MessageBox.Show($"File stored to : {absolutePath}\n Click 'OK' to preview",
                        "Check the downloaded data",
                        MessageBoxButtons.OK,
                        MessageBoxIcon.Information);

                    if (dialog_result == DialogResult.OK)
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
                            MessageBox.Show($"Error opening file: \n {ex.Message}",
                                "File Error!",
                                MessageBoxButtons.OK,
                                MessageBoxIcon.Warning
                            );
                            Console.WriteLine($"Error opening file: {ex.Message}");
                        }
                    }
                }
            }
        }

        private void inputDialogADCS_Load(object sender, EventArgs e)
        {
            btn_verify_adcs.Enabled = false;
        }

        private void rTBox_adsc_raw_data_TextChanged(object sender, EventArgs e)
        {
            if (string.IsNullOrEmpty(rTBox_adsc_raw_data.Text))
            {
                btn_verify_adcs.Enabled = false;
            }
            else
            {
                btn_verify_adcs.Enabled = true;
            }
        }
    }
}
