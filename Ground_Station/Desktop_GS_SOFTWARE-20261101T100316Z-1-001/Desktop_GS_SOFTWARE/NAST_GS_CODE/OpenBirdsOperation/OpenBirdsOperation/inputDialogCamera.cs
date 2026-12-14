using DocumentFormat.OpenXml.Office2013.ExcelAc;
using OfficeOpenXml;
using OfficeOpenXml.Style;
using System;
using System.Collections.Generic;
using System.Data;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace OpenBirdsOperation
{
    public partial class inputDialogCamera : Form
    {
        public string savingCAMRootPath;
        public string CAMRootPAth;
        public operationMain formMain;

        public DateTime dtAppStart = DateTime.UtcNow;

        Image image;

        byte[] imageBytes;
        List<byte[]> decodedImages = new List<byte[]>();
        List<Tuple<int, int>> decodedImageRanges = new List<Tuple<int, int>>(); // (relStartPkt, pktCount)
        int currentImageIdx = 0;
        Button btnPrevImg;
        Button btnNextImg;
        Label lblTargetImg;
        NumericUpDown numTargetImg;
        Button btnDlTargetImg;
        Button btnFetchPair;
        Button btnDecodeCamLog;

        public inputDialogCamera()
        {
            InitializeComponent();
            operationMain.ApplyDecoderDialogTheme(this, operationMain.IsDarkThemeActive);
            LoadS2sDefaultLogo();
            InitMultiImageNavButtons();
        }

        private void LoadS2sDefaultLogo()
        {
            try
            {
                if (pictureBox_img == null) return;
                string[] candidates = new[]
                {
                    Path.Combine(Application.StartupPath, "Images", "s2s_logo.png"),
                    Path.Combine(Application.StartupPath, "OpenBirdsOperation", "Images", "s2s_logo.png"),
                    Path.Combine(Application.StartupPath, "..", "..", "Images", "s2s_logo.png"),
                    Path.Combine(Application.StartupPath, "..", "..", "..", "Images", "s2s_logo.png")
                };
                foreach (string p in candidates)
                {
                    if (File.Exists(p))
                    {
                        Image logo = Image.FromFile(p);
                        pictureBox_img.Image = logo;
                        pictureBox_img.InitialImage = logo;
                        pictureBox_img.SizeMode = PictureBoxSizeMode.Zoom;
                        break;
                    }
                }
            }
            catch { }
        }

        private void InitMultiImageNavButtons()
        {
            lblTargetImg = new Label
            {
                Text = "ID:",
                AutoSize = true,
                Font = new Font("Microsoft Sans Serif", 8F, FontStyle.Bold),
                Location = new Point(Math.Max(10, groupBox1.Width - 430), 17),
                Anchor = AnchorStyles.Top | AnchorStyles.Right
            };
            numTargetImg = new NumericUpDown
            {
                Minimum = 1,
                Maximum = 255,
                Value = 1,
                Size = new Size(44, 20),
                Font = new Font("Consolas", 8.5F, FontStyle.Bold),
                Location = new Point(Math.Max(35, groupBox1.Width - 404), 14),
                Anchor = AnchorStyles.Top | AnchorStyles.Right
            };
            btnFetchPair = new Button
            {
                Text = "Fetch Pair",
                Size = new Size(72, 22),
                Location = new Point(Math.Max(82, groupBox1.Width - 355), 14),
                Anchor = AnchorStyles.Top | AnchorStyles.Right,
                BackColor = Color.FromArgb(13, 148, 136),
                ForeColor = Color.White,
                FlatStyle = FlatStyle.Flat,
                Font = new Font("Microsoft Sans Serif", 7.8F, FontStyle.Bold)
            };
            btnFetchPair.Click += (s, e) =>
            {
                if (formMain != null)
                {
                    int pairId = Math.Max(1, Math.Min(255, (int)numTargetImg.Value));
                    ResetForNewDownload();
                    groupBox1.Text = $"Image Parser — Fetching Pair #{pairId} (CC {pairId:X2} 00)...";
                    formMain.TransmitFetchCamPairCommand(pairId);
                }
            };
            btnDlTargetImg = new Button
            {
                Text = "DL Img",
                Size = new Size(56, 22),
                Location = new Point(Math.Max(158, groupBox1.Width - 278), 14),
                Anchor = AnchorStyles.Top | AnchorStyles.Right,
                BackColor = Color.FromArgb(37, 99, 235),
                ForeColor = Color.White,
                FlatStyle = FlatStyle.Flat,
                Font = new Font("Microsoft Sans Serif", 7.8F, FontStyle.Bold)
            };
            btnDlTargetImg.Click += (s, e) =>
            {
                if (formMain != null)
                {
                    int imgNum = (int)numTargetImg.Value;
                    ResetForNewDownload();
                    groupBox1.Text = imgNum > 0
                        ? $"Image Parser — Downlinking Image #{imgNum} from Flash CAM..."
                        : "Image Parser — Downlinking Camera Packets from Flash CAM...";
                    formMain.TransmitRealCameraCommand(imgNum);
                }
            };
            btnDecodeCamLog = new Button
            {
                Text = "Decode Log",
                Size = new Size(78, 22),
                Location = new Point(Math.Max(218, groupBox1.Width - 216), 14),
                Anchor = AnchorStyles.Top | AnchorStyles.Right,
                BackColor = Color.FromArgb(109, 40, 217),
                ForeColor = Color.White,
                FlatStyle = FlatStyle.Flat,
                Font = new Font("Microsoft Sans Serif", 7.8F, FontStyle.Bold)
            };
            btnDecodeCamLog.Click += (s, e) => DecodeCamLogFromTextBox();

            btnPrevImg = new Button
            {
                Text = "< Prev",
                Size = new Size(56, 22),
                Location = new Point(Math.Max(10, groupBox1.Width - 122), 14),
                Anchor = AnchorStyles.Top | AnchorStyles.Right,
                Visible = false
            };
            btnPrevImg.Click += (s, e) =>
            {
                if (decodedImages.Count > 1)
                {
                    currentImageIdx = (currentImageIdx - 1 + decodedImages.Count) % decodedImages.Count;
                    ShowCurrentImage();
                }
            };

            btnNextImg = new Button
            {
                Text = "Next >",
                Size = new Size(56, 22),
                Location = new Point(Math.Max(70, groupBox1.Width - 62), 14),
                Anchor = AnchorStyles.Top | AnchorStyles.Right,
                Visible = false
            };
            btnNextImg.Click += (s, e) =>
            {
                if (decodedImages.Count > 1)
                {
                    currentImageIdx = (currentImageIdx + 1) % decodedImages.Count;
                    ShowCurrentImage();
                }
            };

            groupBox1.Controls.Add(lblTargetImg);
            groupBox1.Controls.Add(numTargetImg);
            groupBox1.Controls.Add(btnFetchPair);
            groupBox1.Controls.Add(btnDlTargetImg);
            groupBox1.Controls.Add(btnDecodeCamLog);
            groupBox1.Controls.Add(btnPrevImg);
            groupBox1.Controls.Add(btnNextImg);
            lblTargetImg.BringToFront();
            numTargetImg.BringToFront();
            btnFetchPair.BringToFront();
            btnDlTargetImg.BringToFront();
            btnDecodeCamLog.BringToFront();
            btnPrevImg.BringToFront();
            btnNextImg.BringToFront();
        }

        private void DecodeCamLogFromTextBox()
        {
            try
            {
                string raw = rTBox_cam_raw_data != null ? rTBox_cam_raw_data.Text : "";
                if (string.IsNullOrWhiteSpace(raw))
                {
                    MessageBox.Show("Paste or receive Camera Log hex data (CA D8 ... CA D9) first.", "Camera Log Decoder", MessageBoxButtons.OK, MessageBoxIcon.Information);
                    return;
                }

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

                var info = GsExcelLogger.DecodeCamLogPayload(bytes.ToArray());
                if (info == null || !info.HasAnySummary)
                {
                    MessageBox.Show("Could not find a valid Camera Log frame (CA D8 ... CA D9) in the input.", "Camera Log Decoder", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                    return;
                }

                string report = info.FormatDetailedReport();
                rTBox_cam_raw_data.AppendText("\n\n" + report + "\n");
                MessageBox.Show(report, "Camera Log Decoded", MessageBoxButtons.OK, MessageBoxIcon.Information);
            }
            catch (Exception ex)
            {
                MessageBox.Show("Camera Log decode error: " + ex.Message, "Camera Log Decoder", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }

        private void ShowCurrentImage(int chunksFound = 0, int totalExpected = 0)
        {
            if (decodedImages.Count == 0) return;
            if (currentImageIdx < 0 || currentImageIdx >= decodedImages.Count)
                currentImageIdx = decodedImages.Count - 1;

            imageBytes = decodedImages[currentImageIdx];
            bool multi = decodedImages.Count > 1;
            if (btnPrevImg != null) btnPrevImg.Visible = multi;
            if (btnNextImg != null) btnNextImg.Visible = multi;

            string spanTag = "";
            if (currentImageIdx >= 0 && currentImageIdx < decodedImageRanges.Count)
            {
                var r = decodedImageRanges[currentImageIdx];
                spanTag = $" | Skip={r.Item1} Pkts={r.Item2}";
            }
            string chunkTag = (chunksFound > 0) ? $" | {chunksFound}/{totalExpected}" : "";
            groupBox1.Text = multi
                ? $"Img {currentImageIdx + 1}/{decodedImages.Count} ({imageBytes.Length}B{spanTag}){chunkTag}"
                : $"Image ({imageBytes.Length}B{spanTag}){chunkTag}";
            button_save_pic.Enabled = true;
            button_cam_paraser_ok.Enabled = true;

            try
            {
                using (MemoryStream ms = new MemoryStream(imageBytes))
                {
                    image = Image.FromStream(ms);
                    pictureBox_img.Image = new Bitmap(image);
                }
            }
            catch { }
        }

        public void ResetForNewDownload()
        {
            if (this.IsDisposed) return;
            if (this.InvokeRequired)
            {
                try { this.BeginInvoke(new Action(ResetForNewDownload)); } catch { }
                return;
            }
            rTBox_cam_raw_data.Text = "";
            decodedImages.Clear();
            decodedImageRanges.Clear();
            currentImageIdx = 0;
            imageBytes = null;
            if (pictureBox_img != null) pictureBox_img.Image = null;
            button_save_pic.Enabled = false;
            button_cam_paraser_ok.Enabled = false;
            if (btnPrevImg != null) btnPrevImg.Visible = false;
            if (btnNextImg != null) btnNextImg.Visible = false;
            groupBox1.Text = "Image Parser — Waiting for Camera Download Chunks...";
        }

        public void SyncCameraLines(List<string> lines)
        {
            if (lines == null || lines.Count == 0) return;
            rTBox_cam_raw_data.Text = string.Join(Environment.NewLine, lines) + Environment.NewLine;
            TryLiveRenderImage();
        }

        public void AppendLiveCameraLine(string line)
        {
            if (string.IsNullOrWhiteSpace(line)) return;
            rTBox_cam_raw_data.AppendText(line + Environment.NewLine);
            rTBox_cam_raw_data.SelectionStart = rTBox_cam_raw_data.Text.Length;
            rTBox_cam_raw_data.ScrollToCaret();
            if (line.IndexOf("\"type\":\"NACK\"", StringComparison.OrdinalIgnoreCase) >= 0 ||
                line.IndexOf("[SATELLITE-NACK]", StringComparison.OrdinalIgnoreCase) >= 0)
            {
                groupBox1.Text = "Image Parser — REJECTED (NACK: Flash CAM Empty / Null Data)";
                return;
            }
            TryLiveRenderImage();
        }

        private static bool IsAllZeroOrAllFf(byte[] buf)
        {
            if (buf == null || buf.Length == 0) return true;
            bool allZero = true;
            bool allFf = true;
            for (int i = 0; i < buf.Length; i++)
            {
                if (buf[i] != 0x00) allZero = false;
                if (buf[i] != 0xFF) allFf = false;
                if (!allZero && !allFf) return false;
            }
            return true;
        }

        public void TryLiveRenderImage()
        {
            try
            {
                int chunksFound = 0;
                int totalExpected = 69;
                int prevCount = decodedImages.Count;
                List<Tuple<int, int>> ranges;
                bool hasValidJpeg;
                var allImgs = ReassembleAllCameraImagesFromText(
                    rTBox_cam_raw_data.Text, out chunksFound, out totalExpected, out ranges, out hasValidJpeg);
                if (allImgs != null && allImgs.Count > 0 && hasValidJpeg)
                {
                    decodedImages = allImgs;
                    decodedImageRanges = ranges;
                    if (decodedImages.Count > prevCount)
                    {
                        currentImageIdx = decodedImages.Count - 1;
                    }
                    ShowCurrentImage(chunksFound, totalExpected);
                }
                else if (chunksFound > 0)
                {
                    groupBox1.Text = (chunksFound >= totalExpected && !hasValidJpeg)
                        ? $"No 0xFFD8 SOI in {chunksFound}/{totalExpected} pkts — adjust Skip or use Img#"
                        : $"Image Parser — Receiving {chunksFound}/{totalExpected} Chunks...";
                }
            }
            catch
            {
                // Partial JPEG may not yet have enough scan headers for GDI+ until more chunks arrive
            }
        }

        private void btn_tx_dummy_cam_Click(object sender, EventArgs e)
        {
            if (formMain != null)
            {
                groupBox1.Text = "Image Parser — Capturing Dummy Image via ADCS ('MSN'+'CAM' -> Flash CAM)...";
                formMain.TransmitDummyCameraCommand();
            }
        }

        private void btn_tx_real_cam_Click(object sender, EventArgs e)
        {
            if (formMain != null)
            {
                int imgNum = (numTargetImg != null) ? (int)numTargetImg.Value : 0;
                ResetForNewDownload();
                groupBox1.Text = imgNum > 0
                    ? $"Image Parser — Downlinking Image #{imgNum} from Flash CAM..."
                    : "Image Parser — Downlinking Camera Packets from Flash CAM...";
                formMain.TransmitRealCameraCommand(imgNum);
            }
        }

        private void btn_tx_capture_cam_Click(object sender, EventArgs e)
        {
            if (formMain != null)
            {
                groupBox1.Text = "Image Parser — Capturing Real Camera via ADCS ('MSN'+0xCA -> Flash CAM)...";
                formMain.TransmitRealCameraCaptureCommand();
            }
        }

        private void button_cam_paraser_ok_Click(object sender, EventArgs e)
        {
            if (!string.IsNullOrWhiteSpace(rTBox_cam_raw_data.Text))
            {
                try
                {
                    string rawText = rTBox_cam_raw_data.Text;
                    int chunksFound = 0;
                    int totalExpected = 69;

                    List<Tuple<int, int>> ranges;
                    bool hasValidJpeg;
                    var allImgs = ReassembleAllCameraImagesFromText(
                        rawText, out chunksFound, out totalExpected, out ranges, out hasValidJpeg);

                    if (allImgs != null && allImgs.Count > 0 && hasValidJpeg)
                    {
                        decodedImages = allImgs;
                        decodedImageRanges = ranges;
                        currentImageIdx = decodedImages.Count - 1;
                        ShowCurrentImage(chunksFound, totalExpected);

                        var sizesSummary = string.Join(", ", decodedImages.Select((img, idx) =>
                        {
                            string span = (idx < decodedImageRanges.Count)
                                ? $" (Skip={decodedImageRanges[idx].Item1}, Pkts={decodedImageRanges[idx].Item2})"
                                : "";
                            return $"Img{idx + 1}={img.Length}B{span}";
                        }));
                        MessageBox.Show(
                            $"Successfully Reassembled {decodedImages.Count} Camera Image(s)!\n" +
                            $"Chunks Decoded : {chunksFound} / {totalExpected}\n" +
                            $"Images         : {sizesSummary}\n" +
                            $"Tip            : Use '< Prev' / 'Next >' to view all images, or 'Img# + DL Img' to download any single image.",
                            "CubeSat Photo Reassembled",
                            MessageBoxButtons.OK,
                            MessageBoxIcon.Information);
                    }
                    else
                    {
                        MessageBox.Show(
                            "Could not reassemble a valid JPEG image from the input data.\n" +
                            "Please ensure camera chunks (0xCAFE headers or FFD8..FFD9 hex) are provided.",
                            "Image Reassembly Warning",
                            MessageBoxButtons.OK,
                            MessageBoxIcon.Warning);
                    }
                }
                catch (Exception ex)
                {
                    MessageBox.Show(
                        $"Camera Operation Error:\n{ex.Message}",
                        "Image Processing Failed",
                        MessageBoxButtons.OK,
                        MessageBoxIcon.Error);
                }
            }
            else
            {
                MessageBox.Show("Camera Operation Invalid.", "Empty Operation", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }

        private static List<byte[]> ExtractAllJpegsFromBuffer(byte[] buf, out List<Tuple<int, int>> ranges, int basePktIdx = 0)
        {
            var images = new List<byte[]>();
            ranges = new List<Tuple<int, int>>();
            if (buf == null || buf.Length < 4 || IsAllZeroOrAllFf(buf)) return images;

            int soi = -1;
            int eoi = -1;
            for (int k = 0; k < buf.Length - 1; k++)
            {
                if (buf[k] == 0xFF && buf[k + 1] == 0xD8)
                {
                    if (soi == -1)
                    {
                        soi = k;
                        eoi = -1;
                    }
                    else if (eoi != -1 && eoi > soi)
                    {
                        byte[] img = new byte[eoi - soi];
                        Array.Copy(buf, soi, img, 0, eoi - soi);
                        images.Add(img);
                        int startPkt = basePktIdx + (soi / 128);
                        int endPkt = basePktIdx + ((eoi + 127) / 128);
                        ranges.Add(Tuple.Create(startPkt, Math.Max(1, endPkt - startPkt)));
                        soi = k;
                        eoi = -1;
                    }
                }
                else if (soi != -1 && buf[k] == 0xFF && buf[k + 1] == 0xD9)
                {
                    eoi = k + 2;
                }
            }

            if (soi != -1 && eoi != -1 && eoi > soi)
            {
                byte[] img = new byte[eoi - soi];
                Array.Copy(buf, soi, img, 0, eoi - soi);
                images.Add(img);
                int startPkt = basePktIdx + (soi / 128);
                int endPkt = basePktIdx + ((eoi + 127) / 128);
                ranges.Add(Tuple.Create(startPkt, Math.Max(1, endPkt - startPkt)));
            }
            else if (soi != -1 && buf.Length - soi >= 4)
            {
                int len = buf.Length - soi;
                byte[] partial = new byte[len + 2];
                Array.Copy(buf, soi, partial, 0, len);
                partial[len] = 0xFF;
                partial[len + 1] = 0xD9;
                images.Add(partial);
                int startPkt = basePktIdx + (soi / 128);
                int endPkt = basePktIdx + ((buf.Length + 127) / 128);
                ranges.Add(Tuple.Create(startPkt, Math.Max(1, endPkt - startPkt)));
            }

            return images;
        }

        public static byte[] ReassembleCameraChunksFromText(string rawText, out int chunksFound, out int totalExpected)
        {
            var all = ReassembleAllCameraImagesFromText(rawText, out chunksFound, out totalExpected);
            return (all != null && all.Count > 0) ? all[0] : null;
        }

        public static List<byte[]> ReassembleAllCameraImagesFromText(string rawText, out int chunksFound, out int totalExpected)
        {
            List<Tuple<int, int>> unusedRanges;
            bool unusedValid;
            return ReassembleAllCameraImagesFromText(rawText, out chunksFound, out totalExpected, out unusedRanges, out unusedValid);
        }

        public static List<byte[]> ReassembleAllCameraImagesFromText(
            string rawText, out int chunksFound, out int totalExpected,
            out List<Tuple<int, int>> ranges, out bool hasValidJpeg)
        {
            chunksFound = 0;
            totalExpected = 69;
            ranges = new List<Tuple<int, int>>();
            hasValidJpeg = false;

            if (string.IsNullOrWhiteSpace(rawText))
                return new List<byte[]>();

            var chunkDict = new Dictionary<int, byte[]>();

            // 1. Check for gs_app.c JSON lines:
            //    - {"type":"CAMERA","pkt":1,"total":69,"offset":0,"len":128,"hex":"FFD8..."}
            //    - {"type":"FLASH","pkt":1,"total":69,"addr":75497472,...} followed by [FLASH-HEX] ...
            int pendingFlashIdx = -1;
            var lines = rawText.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries);
            foreach (var line in lines)
            {
                if (line.IndexOf("\"FLASH\"", StringComparison.OrdinalIgnoreCase) >= 0)
                {
                    Match mPkt = Regex.Match(line, "\"pkt\"\\s*:\\s*(\\d+)");
                    Match mTot = Regex.Match(line, "\"total\"\\s*:\\s*(\\d+)");
                    Match mAddr = Regex.Match(line, "\"addr\"\\s*:\\s*(\\d+)");
                    if (mTot.Success)
                    {
                        int t = int.Parse(mTot.Groups[1].Value);
                        if (t > 0 && t <= 65535) totalExpected = t;
                    }
                    int idx = chunkDict.Count;
                    if (mAddr.Success)
                    {
                        ulong addr = ulong.Parse(mAddr.Groups[1].Value);
                        ulong baseAddr = 0;
                        if (addr >= 0x05800000UL && addr < 0x06800000UL) baseAddr = 0x05800000UL;
                        else if (addr >= 0x04800000UL && addr < 0x05800000UL) baseAddr = 0x04800000UL;
                        if (baseAddr > 0 && ((addr - baseAddr) % 128UL) == 0UL)
                        {
                            idx = (int)((addr - baseAddr) / 128UL);
                        }
                        else if (mPkt.Success)
                        {
                            int p = int.Parse(mPkt.Groups[1].Value);
                            idx = p > 0 ? p - 1 : 0;
                        }
                    }
                    else if (mPkt.Success)
                    {
                        int p = int.Parse(mPkt.Groups[1].Value);
                        idx = p > 0 ? p - 1 : 0;
                    }
                    pendingFlashIdx = idx;
                    continue;
                }

                if (line.IndexOf("[FLASH-HEX]", StringComparison.OrdinalIgnoreCase) >= 0)
                {
                    int tagIdx = line.IndexOf("[FLASH-HEX]", StringComparison.OrdinalIgnoreCase);
                    string hexOnly = Regex.Replace(line.Substring(tagIdx + "[FLASH-HEX]".Length), @"[^0-9a-fA-F]", "");
                    if (hexOnly.Length >= 4 && hexOnly.Length % 2 == 0)
                    {
                        byte[] cBytes = new byte[hexOnly.Length / 2];
                        for (int b = 0; b < cBytes.Length; b++)
                            cBytes[b] = Convert.ToByte(hexOnly.Substring(b * 2, 2), 16);

                        int pIdx = pendingFlashIdx >= 0 ? pendingFlashIdx : chunkDict.Count;
                        if (!IsAllZeroOrAllFf(cBytes))
                        {
                            chunkDict[pIdx] = cBytes;
                        }
                    }
                    pendingFlashIdx = -1;
                    continue;
                }

                if (line.IndexOf("\"CAMERA\"", StringComparison.OrdinalIgnoreCase) >= 0 &&
                    line.IndexOf("\"hex\"", StringComparison.OrdinalIgnoreCase) >= 0)
                {
                    Match mHex = Regex.Match(line, "\"hex\"\\s*:\\s*\"([0-9a-fA-F]+)\"");
                    if (mHex.Success)
                    {
                        string hx = mHex.Groups[1].Value;
                        if (hx.Length >= 2 && hx.Length % 2 == 0)
                        {
                            byte[] cBytes = new byte[hx.Length / 2];
                            for (int b = 0; b < cBytes.Length; b++)
                                cBytes[b] = Convert.ToByte(hx.Substring(b * 2, 2), 16);

                            int pIdx = chunkDict.Count;
                            Match mOff = Regex.Match(line, "\"offset\"\\s*:\\s*(\\d+)");
                            Match mPkt = Regex.Match(line, "\"pkt\"\\s*:\\s*(\\d+)");
                            Match mTot = Regex.Match(line, "\"total\"\\s*:\\s*(\\d+)");
                            if (mTot.Success)
                            {
                                int t = int.Parse(mTot.Groups[1].Value);
                                if (t > 0 && t <= 65535) totalExpected = t;
                            }
                            if (mOff.Success)
                            {
                                int off = int.Parse(mOff.Groups[1].Value);
                                pIdx = off / 128;
                            }
                            else if (mPkt.Success)
                            {
                                int p = int.Parse(mPkt.Groups[1].Value);
                                pIdx = p > 0 ? p - 1 : 0;
                            }
                            if (!IsAllZeroOrAllFf(cBytes))
                            {
                                chunkDict[pIdx] = cBytes;
                            }
                        }
                    }
                }
            }

            // 2. Extract hex bytes from non-JSON lines (supports both space-separated "CA FE ..." and continuous "FFD8FFE0...")
            var byteList = new List<byte>();
            foreach (var line in lines)
            {
                if (line.IndexOf("\"CAMERA\"", StringComparison.OrdinalIgnoreCase) >= 0 ||
                    line.IndexOf("\"FLASH\"", StringComparison.OrdinalIgnoreCase) >= 0)
                    continue;

                if (chunkDict.Count > 0 &&
                    line.IndexOf("[FLASH-HEX]", StringComparison.OrdinalIgnoreCase) >= 0)
                    continue;

                string workLine = line;
                int tagIdx = workLine.IndexOf("[CAMERA-HEX]", StringComparison.OrdinalIgnoreCase);
                if (tagIdx >= 0)
                {
                    workLine = workLine.Substring(tagIdx + "[CAMERA-HEX]".Length);
                }
                else
                {
                    int flashTagIdx = workLine.IndexOf("[FLASH-HEX]", StringComparison.OrdinalIgnoreCase);
                    if (flashTagIdx >= 0)
                    {
                        workLine = workLine.Substring(flashTagIdx + "[FLASH-HEX]".Length);
                    }
                }

                // First check for continuous hex runs (> 4 chars) or 2-char hex tokens
                var tokenMatches = Regex.Matches(workLine, @"\b[0-9a-fA-F]{2,}\b");
                foreach (Match tm in tokenMatches)
                {
                    string val = tm.Value;
                    if (val.Length == 2)
                    {
                        byteList.Add(Convert.ToByte(val, 16));
                    }
                    else if (val.Length >= 8 && val.Length % 2 == 0)
                    {
                        for (int k = 0; k < val.Length; k += 2)
                        {
                            byteList.Add(Convert.ToByte(val.Substring(k, 2), 16));
                        }
                    }
                }
            }

            byte[] allBytes = byteList.ToArray();

            // 3. Scan for 0xCA 0xFE (or 0xFE 0xCA) 14-byte headers in allBytes
            int i = 0;
            int firstMagicIdx = -1;
            while (i <= allBytes.Length - 14)
            {
                bool isMagic = (allBytes[i] == 0xCA && allBytes[i + 1] == 0xFE) ||
                               (allBytes[i] == 0xFE && allBytes[i + 1] == 0xCA);
                if (isMagic)
                {
                    if (firstMagicIdx == -1) firstMagicIdx = i;

                    ushort pIdx = (ushort)(allBytes[i + 2] | (allBytes[i + 3] << 8));
                    ushort tot = (ushort)(allBytes[i + 4] | (allBytes[i + 5] << 8));
                    uint offset = (uint)(allBytes[i + 6] | (allBytes[i + 7] << 8) | (allBytes[i + 8] << 16) | (allBytes[i + 9] << 24));
                    ushort dlen = (ushort)(allBytes[i + 10] | (allBytes[i + 11] << 8));

                    if (dlen == 0 || dlen > 128) dlen = 128;
                    if (tot > 0 && tot <= 65535) totalExpected = tot;

                    int normIdx = (offset > 0 && offset % 128 == 0) ? (int)(offset / 128) : (pIdx > 0 && !chunkDict.ContainsKey(0) && pIdx <= totalExpected ? pIdx - 1 : pIdx);

                    if (i + 14 + dlen <= allBytes.Length)
                    {
                        byte[] chunkData = new byte[dlen];
                        Array.Copy(allBytes, i + 14, chunkData, 0, dlen);
                        if (!IsAllZeroOrAllFf(chunkData))
                        {
                            chunkDict[normIdx] = chunkData;
                        }
                        i += 14 + dlen;
                        continue;
                    }
                }
                i++;
            }

            // 4. Check for leading Chunk 0 bytes before first CA FE (starting with FFD8)
            if (firstMagicIdx > 0 && !chunkDict.ContainsKey(0))
            {
                for (int j = 0; j <= firstMagicIdx - 2; j++)
                {
                    if (allBytes[j] == 0xFF && allBytes[j + 1] == 0xD8)
                    {
                        int len = Math.Min(128, firstMagicIdx - j);
                        byte[] c0 = new byte[len];
                        Array.Copy(allBytes, j, c0, 0, len);
                        chunkDict[0] = c0;
                        break;
                    }
                }
            }

            chunksFound = chunkDict.Count;

            // 5. Assemble chunks in sequence
            if (chunksFound > 0)
            {
                int maxIdx = chunkDict.Keys.Max();
                int minIdx = chunkDict.Keys.Min();
                using (MemoryStream ms = new MemoryStream())
                {
                    for (int idx = minIdx; idx <= maxIdx; idx++)
                    {
                        if (chunkDict.ContainsKey(idx))
                        {
                            byte[] cd = chunkDict[idx];
                            ms.Write(cd, 0, cd.Length);
                        }
                        else
                        {
                            byte[] blank = new byte[128];
                            ms.Write(blank, 0, blank.Length);
                        }
                    }
                    byte[] assembled = ms.ToArray();
                    if (IsAllZeroOrAllFf(assembled))
                    {
                        chunksFound = 0;
                        return new List<byte[]>();
                    }

                    var multi = ExtractAllJpegsFromBuffer(assembled, out ranges, minIdx);
                    if (multi.Count > 0)
                    {
                        hasValidJpeg = true;
                        return multi;
                    }
                    return new List<byte[]> { assembled };
                }
            }

            // 6. Fallback for raw FFD8 ... FFD9 streams (supports Image 1 + Image 2 + ... + Image N)
            if (IsAllZeroOrAllFf(allBytes))
            {
                return new List<byte[]>();
            }
            var rawImgs = ExtractAllJpegsFromBuffer(allBytes, out ranges, 0);
            if (rawImgs.Count > 0)
            {
                hasValidJpeg = true;
                chunksFound = (rawImgs.Sum(x => x.Length) + 127) / 128;
                return rawImgs;
            }

            return new List<byte[]>();
        }

        private void button_cancel_cam_Click(object sender, EventArgs e)
        {
            rTBox_cam_raw_data.Text = "";
            this.Close();
        }

        private void inputDialogCamera_Load(object sender, EventArgs e)
        {
            button_save_pic.Enabled = false;
            button_cam_paraser_ok.Enabled = false;
            btn_verify_image_data.Enabled = false;
            btn_decode_log.Enabled = false;
            btn_save_actual_log.Enabled=false;
        }

        private byte[] HexStringToByteArray(string hex)
        {
            int length = hex.Length;
            byte[] bytes = new byte[length / 2];
            for (int i = 0; i < length; i += 2)
            {
                bytes[i / 2] = Convert.ToByte(hex.Substring(i, 2), 16);
            }
            return bytes;
        }

        private void button_save_pic_Click(object sender, EventArgs e)
        {
            try
            {
                savingCAMRootPath = operationMain.ResolveStorageDir("CAM_DETAILS");

                DateTime dt = DateTime.UtcNow;
                string time = dt.ToString("yyyyMMdd_HHmmss");
                if (decodedImages.Count > 1)
                {
                    var savedPaths = new List<string>();
                    for (int idx = 0; idx < decodedImages.Count; idx++)
                    {
                        byte[] imgData = decodedImages[idx];
                        string ext = (imgData != null && imgData.Length >= 2 && imgData[0] == 0xFF && imgData[1] == 0xD8) ? ".jpg" : ".png";
                        string fileName = $"{time}_cam_img{idx + 1:D2}{ext}";
                        string absolutePath = System.IO.Path.Combine(savingCAMRootPath, fileName);
                        File.WriteAllBytes(absolutePath, imgData);
                        savedPaths.Add(absolutePath);
                    }
                    MessageBox.Show(
                        $"Saved all {savedPaths.Count} images in:\n" + string.Join("\n", savedPaths),
                        "Saving completed!",
                        MessageBoxButtons.OK,
                        MessageBoxIcon.Information,
                        MessageBoxDefaultButton.Button1
                    );
                }
                else
                {
                    string fileName = time + "_cam_image.png";
                    string absolutePath = System.IO.Path.Combine(savingCAMRootPath, fileName);
                    GsExcelLogger.SaveCameraImagePng(absolutePath, imageBytes);

                    MessageBox.Show(
                        $"Image Stored in {absolutePath}",
                        "Saving completed!",
                        MessageBoxButtons.OK,
                        MessageBoxIcon.Information,
                        MessageBoxDefaultButton.Button1
                    );
                }
            }
            catch (Exception ex)
            {
                MessageBox.Show(
                           $"Image storing Operation Invalid \n {ex.Message}",
                           "Storing Failed",
                           MessageBoxButtons.OK,
                           MessageBoxIcon.Exclamation,
                           MessageBoxDefaultButton.Button1
                );
            }
        }

        private static List<CameraChunkRecord> ParseCameraChunkRecords(string rawText)
        {
            var list = new List<CameraChunkRecord>();
            if (string.IsNullOrWhiteSpace(rawText)) return list;

            DateTime now = DateTime.UtcNow;
            var lines = rawText.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries);
            int prevPkt = 0;

            foreach (var line in lines)
            {
                if (line.IndexOf("\"CAMERA\"", StringComparison.OrdinalIgnoreCase) >= 0 &&
                    line.IndexOf("\"hex\"", StringComparison.OrdinalIgnoreCase) >= 0)
                {
                    Match mHex = Regex.Match(line, "\"hex\"\\s*:\\s*\"([0-9a-fA-F]+)\"");
                    if (!mHex.Success) continue;
                    string hx = mHex.Groups[1].Value;
                    if (hx.Length < 2 || hx.Length % 2 != 0) continue;

                    byte[] cBytes = new byte[hx.Length / 2];
                    for (int b = 0; b < cBytes.Length; b++)
                        cBytes[b] = Convert.ToByte(hx.Substring(b * 2, 2), 16);
                    if (IsAllZeroOrAllFf(cBytes)) continue;

                    Match mPkt = Regex.Match(line, "\"pkt\"\\s*:\\s*(\\d+)");
                    Match mTot = Regex.Match(line, "\"total\"\\s*:\\s*(\\d+)");
                    Match mOff = Regex.Match(line, "\"offset\"\\s*:\\s*(\\d+)");
                    Match mLen = Regex.Match(line, "\"len\"\\s*:\\s*(\\d+)");

                    int pkt = mPkt.Success ? int.Parse(mPkt.Groups[1].Value) : (list.Count + 1);
                    int tot = mTot.Success ? int.Parse(mTot.Groups[1].Value) : 0;
                    uint off = mOff.Success ? uint.Parse(mOff.Groups[1].Value) : (uint)((pkt > 0 ? pkt - 1 : 0) * 128);
                    int dlen = mLen.Success ? int.Parse(mLen.Groups[1].Value) : cBytes.Length;

                    int lostBefore = (prevPkt > 0 && pkt > prevPkt + 1) ? (pkt - prevPkt - 1) : (prevPkt == 0 && pkt > 1 ? pkt - 1 : 0);
                    string lossStat = lostBefore > 0 ? $"LOST {lostBefore} PKT(S)" : (pkt == prevPkt ? "DUPLICATE" : "OK");
                    prevPkt = pkt;

                    bool soi = false, eoi = false;
                    for (int k = 0; k < cBytes.Length - 1; k++)
                    {
                        if (cBytes[k] == 0xFF && cBytes[k + 1] == 0xD8) soi = true;
                        if (cBytes[k] == 0xFF && cBytes[k + 1] == 0xD9) eoi = true;
                    }

                    list.Add(new CameraChunkRecord
                    {
                        Index = list.Count + 1,
                        TimestampUtc = now,
                        ElapsedSec = list.Count,
                        PktNum = pkt,
                        TotalPkts = tot,
                        Offset = off,
                        DataLen = dlen,
                        HasSoi = soi,
                        HasEoi = eoi,
                        LostBefore = lostBefore,
                        LossStatus = lossStat,
                        RawHex = GsExcelLogger.BytesToSpacedHex(cBytes, 0, cBytes.Length),
                        RawBytes = cBytes
                    });
                }
            }
            return list;
        }

        private void btn_verify_image_data_Click(object sender, EventArgs e)
        {
            try
            {
                string rawText = rTBox_cam_raw_data.Text;
                savingCAMRootPath = operationMain.ResolveStorageDir("CAM_DETAILS");
                DateTime dt = DateTime.UtcNow;
                string time = dt.ToString("yyyyMMdd_HHmmss");
                string absolutePath = System.IO.Path.Combine(savingCAMRootPath, time + "_CAM_Data_Verification.xlsx");

                // 1. Modern JSON / live camera chunk format with packet-loss tracking
                var liveChunks = ParseCameraChunkRecords(rawText);
                if (liveChunks.Count > 0)
                {
                    int cf, te;
                    byte[] img = ReassembleCameraChunksFromText(rawText, out cf, out te);
                    var loss = GsExcelLogger.ComputeIndexedLossStats("CAMERA", liveChunks.Select(c => c.PktNum), liveChunks.Select(c => c.TotalPkts));
                    GsExcelLogger.WriteCameraExcel(absolutePath, liveChunks, loss, img);
                    btn_get_image_data.Enabled = true;

                    DialogResult dr = MessageBox.Show(
                        $"Camera Data saved to Excel:\n{absolutePath}\n\n" +
                        $"Chunks Received: {loss.ReceivedTotal} (Unique: {loss.UniqueReceived}/{loss.ExpectedTotal})\n" +
                        $"Packet Loss    : {loss.MissingCount} ({loss.LossPercent:F2}%)\n" +
                        $"Missing Chunks : {loss.MissingList}\n\n" +
                        "Click 'OK' to open Excel file.",
                        "Camera Excel Export Complete",
                        MessageBoxButtons.OKCancel,
                        MessageBoxIcon.Information);
                    if (dr == DialogResult.OK)
                    {
                        try { Process.Start(new ProcessStartInfo { FileName = absolutePath, UseShellExecute = true }); } catch { }
                    }
                    return;
                }

                // 2. Legacy AX.25 hex format fallback
                string rawCAMSRx = rawText.Replace(" ", "").Replace("\r", "").Replace("\t", "").Replace("\n", "").ToUpper();
                string sequenceToExclude = "404040404040E0729C64A692406103F0";
                string result = RemoveAndSeparateSequences(rawCAMSRx, sequenceToExclude);

                saveToExcel(result, absolutePath);
                btn_get_image_data.Enabled = true;
            }
            catch (Exception ex)
            {
                MessageBox.Show(
                       $"CAMERA Operation Invalid \n {ex.Message}",
                       "Please input valid raw data",
                       MessageBoxButtons.OK,
                       MessageBoxIcon.Error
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

        static void saveToExcel(string result, string absolutePath)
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

        private void btn_get_image_data_Click(object sender, EventArgs e)
        {
            rTBox_cam_raw_data.Text = "";
            using (OpenFileDialog openFileDialog = new OpenFileDialog())
            {
                openFileDialog.Filter = "Camera Data / Excel / Text Files|*.xlsx;*.xlsm;*.txt;*.log;*.json|All Files|*.*";

                if (openFileDialog.ShowDialog() == DialogResult.OK)
                {
                    string filePath = openFileDialog.FileName;
                    if (filePath.EndsWith(".xlsx", StringComparison.OrdinalIgnoreCase) ||
                        filePath.EndsWith(".xlsm", StringComparison.OrdinalIgnoreCase))
                    {
                        ReadExcelFile(filePath);
                    }
                    else
                    {
                        try
                        {
                            rTBox_cam_raw_data.Text = File.ReadAllText(filePath);
                            button_cam_paraser_ok.Enabled = true;
                            btn_save_actual_log.Enabled = true;
                            TryLiveRenderImage();
                        }
                        catch (Exception ex)
                        {
                            MessageBox.Show($"Error reading camera data file: {ex.Message}", "Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
                        }
                    }
                }
            }
        }

        private void ReadExcelFile(string filePath)
        {
            // Check if the file exists
            if (File.Exists(filePath))
            {
                try
                {
                    // Set the license context to NonCommercial (or Commercial for commercial use)
                    ExcelPackage.LicenseContext = OfficeOpenXml.LicenseContext.NonCommercial;

                    // Open the Excel file
                    using (var package = new ExcelPackage(new FileInfo(filePath)))
                    {
                        // Get the first worksheet (assuming it's the one you're interested in)
                        var worksheet = package.Workbook.Worksheets[0];

                        // Start from row 2 (to skip the header row) and column 4 (Raw Data)
                        int rowIndex = 2;

                        // Get the number of rows in the worksheet
                        int totalRows = worksheet.Dimension.End.Row;

                        // Loop through all rows from row 2 onward in column 4 (Raw Data)
                        while (rowIndex <= totalRows)
                        {
                            // Get the value from column 3 (Raw Data) for the current row
                            var rawData = worksheet.Cells[rowIndex, 4].Text;


                            // Print the raw data to the console (or you can use a ListBox or DataGridView to display it in the UI)
                            Console.WriteLine($"Row {rowIndex}: {rawData}");
                            // Append the raw data to the RichTextBox
                            rTBox_cam_raw_data.AppendText(rawData + Environment.NewLine);

                            button_cam_paraser_ok.Enabled = true;
                            btn_save_actual_log.Enabled = true;

                            // You can display the data in a message box or any other UI component as needed
                            // MessageBox.Show(rawData);

                            rowIndex++; // Move to the next row
                        }
                    }
                }
                catch (Exception ex)
                {
                    // Handle exceptions (e.g., file read errors)
                    MessageBox.Show($"Error reading the Excel file: {ex.Message}", "Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
                }
            }
            else
            {
                MessageBox.Show("The selected file does not exist.", "File Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }

        private void rTBox_cam_raw_data_TextChanged(object sender, EventArgs e)
        {
            if (string.IsNullOrEmpty(rTBox_cam_raw_data.Text))
            {
                btn_verify_image_data.Enabled = false;
                btn_decode_log.Enabled = false;
                button_cam_paraser_ok.Enabled = false;
                btn_save_actual_log.Enabled = false;
            }
            else
            {
                btn_verify_image_data.Enabled = true;
                btn_decode_log.Enabled = true;
                button_cam_paraser_ok.Enabled = true;
                btn_save_actual_log.Enabled = true;
            }
        }

        private void btn_decode_log_Click(object sender, EventArgs e)
        {
            try
            {
                string rawCAMSRx = rTBox_cam_raw_data.Text;
                rawCAMSRx = rawCAMSRx.Replace(" ", "").Replace("\r", "").Replace("\t", "").Replace("\n", "");

                rawCAMSRx = rawCAMSRx.ToUpper();

                string sequenceToExclude = "404040404040E0729C64A692406103F0";

                string result;

                // Loop to handle all occurrences of sequenceToExclude
                result = RemoveAndSeparateSequences(rawCAMSRx, sequenceToExclude);

                Console.WriteLine(result);

                savingCAMRootPath = operationMain.ResolveStorageDir("CAM_DETAILS/CAM_LOGS");
                DateTime dt = DateTime.UtcNow;
                string time = dt.ToString("yyyyMMdd_HHmmss");
                string folderPath = savingCAMRootPath;
                string fileName;
                string absolutePath;

                fileName = time + "_CAM_LOG_Data_Verification.xlsx";
                absolutePath = System.IO.Path.Combine(folderPath, fileName);
                LOGsaveToExcel(result, absolutePath);
                btn_get_log.Enabled = true;
                rTBox_cam_raw_data.Text = "";

            }
            catch (Exception ex)
            {
                MessageBox.Show(
                       $"CAMERA LOG Operation Invalid \n {ex.Message}",
                       "Please input valid raw data",
                       MessageBoxButtons.OK,
                       MessageBoxIcon.Error
                );
            }
        }

        static void LOGsaveToExcel(string result, string absolutePath)
        {
            // Set the license context to NonCommercial or Commercial based on your use case
            ExcelPackage.LicenseContext = OfficeOpenXml.LicenseContext.NonCommercial;  // or LicenseContext.Commercial for commercial use

            if (!File.Exists(absolutePath))
            {
                // Create a new Excel file if it doesn't exist
                using (var package = new ExcelPackage(new FileInfo(absolutePath)))
                {
                    // Add a worksheet to the package
                    var worksheet = package.Workbook.Worksheets.Add("Raw_Data");

                    // Add headers to the first row
                    worksheet.Cells[1, 1].Value = "Packet Type";     // Column A: Packet Type
                    worksheet.Cells[1, 2].Value = "Packet Number";   // Column B: Packet Number
                    worksheet.Cells[1, 3].Value = "Count Packet";   // Column C: count packet
                    worksheet.Cells[1, 4].Value = "Raw Data";        // Column D: Raw Data 

                    worksheet.Columns[1].AutoFit();
                    worksheet.Columns[2].AutoFit();
                    worksheet.Columns[3].AutoFit();
                    worksheet.Columns[4].AutoFit();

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

        private void btn_get_log_Click(object sender, EventArgs e)
        {
            rTBox_cam_raw_data.Text = "";
            // Create an OpenFileDialog to allow the user to select an Excel file
            using (OpenFileDialog openFileDialog = new OpenFileDialog())
            {
                openFileDialog.Filter = "Excel Files|*.xlsx;*.xlsm"; // Allow only Excel files

                // If the user selects a file and clicks 'OK'
                if (openFileDialog.ShowDialog() == DialogResult.OK)
                {
                    string filePath = openFileDialog.FileName; // Get the selected file's path
                    ReadExcelFile(filePath); // Call the method to read the data from the selected file
                }
            }
        }

        private void btn_save_actual_log_Click(object sender, EventArgs e)
        {

            if (!string.IsNullOrWhiteSpace(rTBox_cam_raw_data.Text))
            {

                try
                {
                    string rawCAMSRx = rTBox_cam_raw_data.Text;
                    rawCAMSRx = rawCAMSRx.Replace(" ", "").Replace("\r", "").Replace("\t", "").Replace("\n", "");

                    rawCAMSRx = rawCAMSRx.ToUpper();

                    string sequenceToExclude = "58FF";

                    string result;

                    // Loop to handle all occurrences of sequenceToExclude
                    result = RemoveAndSeparateSequences_LOG(rawCAMSRx, sequenceToExclude);

                    Console.WriteLine(result);

                    savingCAMRootPath = "../Storage/CAM_DETAILS/CAM_LOGS";
                    Properties.Settings.Default.savePathCAMLOG = savingCAMRootPath;
                    Properties.Settings.Default.Save();

                    CAMRootPAth = Properties.Settings.Default.savePathCAMLOG;

                    DateTime dt = DateTime.UtcNow;
                    string time = dt.ToString("yyyyMMdd_HHmmss");

                    savingCAMRootPath = CAMRootPAth;

                    if (!Directory.Exists(savingCAMRootPath))
                    {
                        Directory.CreateDirectory(savingCAMRootPath);
                    }

                    string rawRxData = result;

                    string folderPath = savingCAMRootPath;
                    string fileName;
                    string absolutePath;

                    fileName = time + "_CAM_LOG_Data.xlsx";
                    absolutePath = System.IO.Path.Combine(folderPath, fileName);
                    ActualLOGsaveToExcel(result, absolutePath);
                    rTBox_cam_raw_data.Text = "";

                }
                catch (Exception ex)
                {
                    MessageBox.Show(
                           $"CAMERA LOG Operation Invalid \n {ex.Message}",
                           "Please input valid raw data",
                           MessageBoxButtons.OK,
                           MessageBoxIcon.Error
                    );
                }
            }
            else
            {
                MessageBox.Show(
                         "Image RGB LOG Operation Invalid \n",
                         "Empty Field",
                         MessageBoxButtons.OK,
                         MessageBoxIcon.Exclamation,
                         MessageBoxDefaultButton.Button1
                );
            }
        }

        static void ActualLOGsaveToExcel(string result, string absolutePath)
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
                    worksheet.Cells[1, 1].Value = "SN";
                    worksheet.Cells[1, 2].Value = "Raw Data";        
                    worksheet.Cells[1, 3].Value = "Decoded Comments";

                    worksheet.Columns[2].AutoFit();
                    worksheet.Columns[3].AutoFit();

                    // Make the first row bold
                    worksheet.Row(1).Style.Font.Bold = true;

                    // Split the result into parts based on spaces (subsequent sequences)
                    var sequences = result.Split(new[] { '\n' }, StringSplitOptions.RemoveEmptyEntries);

                    int rowIndex = 2; // Starting row in Excel (row 1)

                    int serialNumber = 1; // Starting serial number

                    foreach (var sequence in sequences)
                    {
                        if (sequence.Length >= 2)
                        {
                            string serial = serialNumber.ToString("D2"); // Format serial as 01, 02, etc.

                            worksheet.Cells[rowIndex, 1].Value = serial; // Write Serial Number

                            worksheet.Cells[rowIndex, 2].Value = InsertSpacesAfterEveryTwoBytes(sequence);

                            worksheet.Cells[rowIndex, 3].Formula = $"=IF(ISBLANK(B{rowIndex}),\"\", IFERROR(MID(B{rowIndex},1,2),\"\") & \" \" & IFERROR(MID(B{rowIndex},4,2),\"\") & \" \" & IFERROR(MID(B{rowIndex},7,2),\"\") & \" \" & IFERROR(MID(B{rowIndex},10,2),\"\") & \" \" & IFERROR(MID(B{rowIndex},13,2),\"\") & \" \" & IFERROR(MID(B{rowIndex},16,2),\"\") & \" \" & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},19,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},22,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},25,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},28,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},31,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},34,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},37,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},40,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},43,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},46,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},49,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},52,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},55,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},58,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},61,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},64,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},67,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},70,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},73,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},76,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},79,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},82,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},85,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},88,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},91,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},94,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},97,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},100,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},103,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},106,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},109,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},112,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},115,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},118,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},121,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},124,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},127,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},130,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},133,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},136,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},139,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},142,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},145,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},148,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},151,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},154,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},157,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},160,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},163,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},166,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},169,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},172,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},175,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},178,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},181,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},184,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},187,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},190,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},193,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},196,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},199,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},202,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},205,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},208,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},211,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},214,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},217,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},220,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},223,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},226,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},229,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},232,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},235,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},238,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},241,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},244,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},247,2))),\"\") & IFERROR(CHAR(HEX2DEC(MID(B{rowIndex},249,2))),\"\"))";

                            rowIndex++; // Move to the next row
                            serialNumber++;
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

        static string RemoveAndSeparateSequences_LOG(string input, string sequenceToExclude)
        {
            bool firstOccurrence = true;

            // Replace occurrences of the sequence with a delimiter (space) after the first occurrence
            string result = Regex.Replace(input, sequenceToExclude, match =>
            {
                if (firstOccurrence)
                {
                    firstOccurrence = false;
                    return "58FF\n";  // Return the sequence without a space for the first occurrence
                }
                else
                {
                    return "58FF\n";  // Add space after subsequent occurrences
                }
            });

            return result.Trim(); // Remove any leading/trailing spaces that might remain
        }

    }
}
