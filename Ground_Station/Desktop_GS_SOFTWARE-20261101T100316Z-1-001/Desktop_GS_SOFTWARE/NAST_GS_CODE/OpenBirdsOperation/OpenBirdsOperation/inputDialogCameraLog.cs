using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace OpenBirdsOperation
{
    public class inputDialogCameraLog : Form
    {
        public operationMain formMain;

        private RichTextBox rTBoxRaw;
        private RichTextBox rTBoxDecoded;
        private Button btnFetchLogs;
        private Button btnDecode;
        private Button btnSaveExcel;
        private Button btnClear;
        private Button btnClose;
        private Label lblStatus;
        private int _lastLiveByteCount = 0;

        public inputDialogCameraLog()
        {
            InitializeLayout();
            operationMain.ApplyDecoderDialogTheme(this, operationMain.IsDarkThemeActive);
        }

        private void InitializeLayout()
        {
            this.Text = "Camera_Log_Decoder (CA D8 ... CA D9)";
            this.ClientSize = new Size(920, 540);
            this.StartPosition = FormStartPosition.CenterScreen;
            this.MinimumSize = new Size(760, 440);

            btnFetchLogs = new Button
            {
                Text = "Fetch Cam Logs (0xCB)",
                Location = new Point(12, 10),
                Size = new Size(165, 30),
                BackColor = Color.FromArgb(13, 148, 136),
                ForeColor = Color.White,
                FlatStyle = FlatStyle.Flat,
                Font = new Font("Microsoft Sans Serif", 9F, FontStyle.Bold)
            };
            btnFetchLogs.Click += (s, e) =>
            {
                if (formMain != null)
                {
                    lblStatus.Text = "Transmitting Fetch Camera Logs (53 04 1D D3 F2)...";
                    formMain.TransmitFetchCamLogsCommand();
                }
            };

            btnDecode = new Button
            {
                Text = "Decode Log",
                Location = new Point(185, 10),
                Size = new Size(115, 30),
                BackColor = Color.FromArgb(109, 40, 217),
                ForeColor = Color.White,
                FlatStyle = FlatStyle.Flat,
                Font = new Font("Microsoft Sans Serif", 9F, FontStyle.Bold)
            };
            btnDecode.Click += (s, e) => DecodeAndDisplay(true);

            btnSaveExcel = new Button
            {
                Text = "Save Excel",
                Location = new Point(308, 10),
                Size = new Size(115, 30),
                BackColor = Color.FromArgb(21, 128, 61),
                ForeColor = Color.White,
                FlatStyle = FlatStyle.Flat,
                Font = new Font("Microsoft Sans Serif", 9F, FontStyle.Bold)
            };
            btnSaveExcel.Click += (s, e) => DecodeAndDisplay(true);

            btnClear = new Button
            {
                Text = "Clear",
                Location = new Point(431, 10),
                Size = new Size(80, 30),
                Font = new Font("Microsoft Sans Serif", 9F, FontStyle.Bold)
            };
            btnClear.Click += (s, e) =>
            {
                rTBoxRaw.Text = "";
                _lastLiveByteCount = 0;
                ResetDecodedPlaceholder();
                lblStatus.Text = "Cleared.";
            };

            btnClose = new Button
            {
                Text = "Close",
                Location = new Point(this.ClientSize.Width - 92, 10),
                Size = new Size(80, 30),
                Anchor = AnchorStyles.Top | AnchorStyles.Right,
                Font = new Font("Microsoft Sans Serif", 9F, FontStyle.Bold)
            };
            btnClose.Click += (s, e) => this.Close();

            lblStatus = new Label
            {
                Text = "Ready — waiting for CA D8 ... CA D9 Camera Log",
                Location = new Point(12, 46),
                Size = new Size(896, 18),
                Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right,
                Font = new Font("Microsoft Sans Serif", 8.5F, FontStyle.Bold)
            };

            var grpRaw = new GroupBox
            {
                Text = "Raw Camera Log Hex / JSON",
                Location = new Point(12, 68),
                Size = new Size(430, this.ClientSize.Height - 80),
                Anchor = AnchorStyles.Top | AnchorStyles.Bottom | AnchorStyles.Left,
                Font = new Font("Microsoft Sans Serif", 8.5F, FontStyle.Bold)
            };
            rTBoxRaw = new RichTextBox
            {
                Location = new Point(8, 20),
                Size = new Size(414, grpRaw.Height - 28),
                Anchor = AnchorStyles.Top | AnchorStyles.Bottom | AnchorStyles.Left | AnchorStyles.Right,
                Font = new Font("Consolas", 9F, FontStyle.Regular)
            };
            rTBoxRaw.TextChanged += (s, e) => TryLiveDecode();
            grpRaw.Controls.Add(rTBoxRaw);

            var grpDecoded = new GroupBox
            {
                Text = "Decoded Camera Log (CA D8 ... CA D9)",
                Location = new Point(450, 68),
                Size = new Size(this.ClientSize.Width - 462, this.ClientSize.Height - 80),
                Anchor = AnchorStyles.Top | AnchorStyles.Bottom | AnchorStyles.Left | AnchorStyles.Right,
                Font = new Font("Microsoft Sans Serif", 8.5F, FontStyle.Bold)
            };
            rTBoxDecoded = new RichTextBox
            {
                Location = new Point(8, 20),
                Size = new Size(grpDecoded.Width - 16, grpDecoded.Height - 28),
                Anchor = AnchorStyles.Top | AnchorStyles.Bottom | AnchorStyles.Left | AnchorStyles.Right,
                ReadOnly = true,
                Font = new Font("Consolas", 9.5F, FontStyle.Regular)
            };
            grpDecoded.Controls.Add(rTBoxDecoded);

            this.Controls.Add(btnFetchLogs);
            this.Controls.Add(btnDecode);
            this.Controls.Add(btnSaveExcel);
            this.Controls.Add(btnClear);
            this.Controls.Add(btnClose);
            this.Controls.Add(lblStatus);
            this.Controls.Add(grpRaw);
            this.Controls.Add(grpDecoded);

            ResetDecodedPlaceholder();
        }

        private void ResetDecodedPlaceholder()
        {
            rTBoxDecoded.Text =
                "Waiting for Camera Log (CA D8 ... CA D9)...\r\n\r\n" +
                "Byte layout:\r\n" +
                "  CA D8        : Start-of-frame header\r\n" +
                "  b:<cnt>/<sz> : Blurry RGB images\r\n" +
                "  c:<cnt>/<sz> : Clear RGB images\r\n" +
                "  d:<cnt>/<sz> : Cloudy RGB images\r\n" +
                "  o:<cnt>/<sz> : Overexposed RGB images\r\n" +
                "  u:<cnt>/<sz> : Underexposed RGB images\r\n" +
                "  n:<cnt>/<sz> : NIR images\r\n" +
                "  0x0A (\\n)    : Line separator\r\n" +
                "  Latest ID    : Latest captured pair ID\r\n" +
                "  AI Codes     : Per-image class code (0001..N)\r\n" +
                "  CA D9 x 5    : End-of-frame footer";
        }

        public void SyncCamLogLines(IEnumerable<string> lines)
        {
            if (lines == null) return;
            var arr = new List<string>(lines);
            if (arr.Count == 0) return;
            rTBoxRaw.Text = string.Join(Environment.NewLine, arr) + Environment.NewLine;
            rTBoxRaw.SelectionStart = rTBoxRaw.Text.Length;
            rTBoxRaw.ScrollToCaret();
            TryLiveDecode();
        }

        public void AppendLiveCamLogLine(string line)
        {
            if (string.IsNullOrWhiteSpace(line)) return;
            rTBoxRaw.AppendText(line + Environment.NewLine);
            rTBoxRaw.SelectionStart = rTBoxRaw.Text.Length;
            rTBoxRaw.ScrollToCaret();
            if (line.IndexOf("\"type\":\"NACK\"", StringComparison.OrdinalIgnoreCase) >= 0 ||
                line.IndexOf("[SATELLITE-NACK]", StringComparison.OrdinalIgnoreCase) >= 0)
            {
                lblStatus.Text = "REJECTED (NACK: Flash CAM_LOG Empty / Out of Range)";
                return;
            }
            TryLiveDecode();
        }

        private static List<byte> ExtractHexBytes(string raw)
        {
            var bytes = new List<byte>();
            var jsonHexMatches = Regex.Matches(raw, "\"hex\"\\s*:\\s*\"([0-9a-fA-F]+)\"");
            if (jsonHexMatches.Count > 0)
            {
                foreach (Match m in jsonHexMatches)
                {
                    string hx = m.Groups[1].Value;
                    for (int i = 0; i + 1 < hx.Length; i += 2)
                        bytes.Add(Convert.ToByte(hx.Substring(i, 2), 16));
                }
            }
            else
            {
                string cleanHex = Regex.Replace(raw, @"[^0-9A-Fa-f]", "");
                for (int i = 0; i + 1 < cleanHex.Length; i += 2)
                    bytes.Add(Convert.ToByte(cleanHex.Substring(i, 2), 16));
            }
            return bytes;
        }

        private void TryLiveDecode()
        {
            try
            {
                string raw = rTBoxRaw.Text;
                if (string.IsNullOrWhiteSpace(raw)) return;
                if (raw.IndexOf("CAD8", StringComparison.OrdinalIgnoreCase) < 0 &&
                    raw.IndexOf("CA D8", StringComparison.OrdinalIgnoreCase) < 0)
                {
                    return;
                }

                var bytes = ExtractHexBytes(raw);
                if (bytes.Count < 4) return;
                var info = GsExcelLogger.DecodeCamLogPayload(bytes.ToArray());
                if (info == null || !info.HasValidFrame) return;

                rTBoxDecoded.Text = info.FormatDetailedReport();
                lblStatus.Text = info.FormatCompactSummary();
                _lastLiveByteCount = bytes.Count;
            }
            catch { }
        }

        private void DecodeAndDisplay(bool saveExcel)
        {
            try
            {
                string raw = rTBoxRaw.Text;
                if (string.IsNullOrWhiteSpace(raw))
                {
                    MessageBox.Show("Paste or receive Camera Log hex data (CA D8 ... CA D9) first.", "Camera_Log_Decoder", MessageBoxButtons.OK, MessageBoxIcon.Information);
                    return;
                }

                var bytes = ExtractHexBytes(raw);
                var info = GsExcelLogger.DecodeCamLogPayload(bytes.ToArray());
                if (info == null || !info.HasValidFrame)
                {
                    MessageBox.Show("Could not find a valid Camera Log frame (CA D8 ... CA D9).", "Camera_Log_Decoder", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                    return;
                }

                rTBoxDecoded.Text = info.FormatDetailedReport();
                lblStatus.Text = info.FormatCompactSummary();

                if (saveExcel)
                {
                    string camLogDir = operationMain.ResolveStorageDir("CAM_DETAILS/CAM_LOGS");
                    string ts = DateTime.UtcNow.ToString("yyyyMMdd_HHmmss");
                    string camLogTxt = Path.Combine(camLogDir, ts + "_CAM_LOG_Decoded.txt");
                    string camLogXlsx = Path.Combine(camLogDir, ts + "_CAM_LOG_Data_Verification.xlsx");
                    GsExcelLogger.WriteDecodedCamLogText(camLogTxt, info, bytes.ToArray());
                    GsExcelLogger.WriteDecodedCamLogExcel(camLogXlsx, info, bytes.ToArray());
                    lblStatus.Text = "Saved TXT & XLSX: " + camLogTxt;
                    MessageBox.Show($"Camera Log decoded and saved to:\n{camLogTxt}\n{camLogXlsx}", "Camera_Log_Decoder", MessageBoxButtons.OK, MessageBoxIcon.Information);
                }
            }
            catch (Exception ex)
            {
                MessageBox.Show("Camera Log decode error: " + ex.Message, "Camera_Log_Decoder", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }
    }
}
