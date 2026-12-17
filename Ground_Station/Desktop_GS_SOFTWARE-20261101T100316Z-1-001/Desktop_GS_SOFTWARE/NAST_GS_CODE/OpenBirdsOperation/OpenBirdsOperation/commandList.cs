using System;
using System.Collections.Generic;
using System.Data;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Text;
using System.Windows.Forms;

using Microsoft.VisualBasic.FileIO;

namespace OpenBirdsOperation
{
    public partial class commandList : Form
    {
        public operationMain formMain;
        public commandList()
        {
            InitializeComponent();
            SetupCommandGrid(dataGridView1);
            SetupCommandGrid(dataGridView2);
            SetupCommandGrid(dataGridView3);
            SetupCommandGrid(missingPacketDataGridView);
            StyleActionButtons();
            operationMain.ApplyDecoderDialogTheme(this, operationMain.IsDarkThemeActive);
        }

        private void StyleActionButtons()
        {
            Action<Button, Color> styleBtn = (b, bg) =>
            {
                if (b == null) return;
                b.UseVisualStyleBackColor = false;
                b.FlatStyle = FlatStyle.Flat;
                b.FlatAppearance.BorderSize = 1;
                b.FlatAppearance.BorderColor = Color.FromArgb(148, 163, 184);
                b.BackColor = bg;
                b.ForeColor = Color.White;
                b.Font = new Font(b.Font.FontFamily, b.Font.Size, FontStyle.Bold);
            };
            styleBtn(button1, Color.FromArgb(30, 64, 175));   // Open
            styleBtn(button2, Color.FromArgb(71, 85, 105));   // Clear Row
            styleBtn(button4, Color.FromArgb(185, 28, 28));   // Clear All
            styleBtn(button3, Color.FromArgb(21, 128, 61));   // Insert
        }

        private void SetupCommandGrid(DataGridView dgv)
        {
            if (dgv == null) return;
            var pktCol = new DataGridViewTextBoxColumn
            {
                Name = dgv.Name + "_PktsDec",
                HeaderText = "Pkts (Dec)",
                Width = 78,
                ReadOnly = true
            };
            pktCol.DefaultCellStyle.Alignment = DataGridViewContentAlignment.MiddleCenter;
            if (dgv.Columns.Count >= 3)
            {
                dgv.Columns.Insert(2, pktCol);
                dgv.Columns[3].Width = 420;
            }
            else
            {
                dgv.Columns.Add(pktCol);
            }
            dgv.Dock = DockStyle.Fill;
            dgv.ScrollBars = ScrollBars.Both;
            dgv.AutoSizeColumnsMode = DataGridViewAutoSizeColumnsMode.Fill;
            if (dgv.Columns.Count >= 4)
            {
                dgv.Columns[0].FillWeight = 28f;
                dgv.Columns[1].FillWeight = 44f;
                dgv.Columns[2].FillWeight = 10f;
                dgv.Columns[3].FillWeight = 18f;
            }
            dgv.CellDoubleClick += DataGridView_AnyCellDoubleClick;
            dgv.CellValueChanged += DataGridView_AnyCellValueChanged;
        }

        public static string ExtractDecimalPacketCount(string rawHex)
        {
            if (string.IsNullOrWhiteSpace(rawHex)) return "";
            var sb = new StringBuilder(26);
            for (int i = 0; i < rawHex.Length; i++)
            {
                char c = rawHex[i];
                if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))
                {
                    sb.Append(c);
                }
            }
            if (sb.Length < 26) return "";
            try
            {
                int val = Convert.ToInt32(sb.ToString().Substring(22, 4), 16);
                return val.ToString();
            }
            catch
            {
                return "";
            }
        }

        private static void AddCommandRow(DataGridView dgv, string cmd, string comments, string remark)
        {
            dgv.Rows.Add(cmd ?? "", comments ?? "", ExtractDecimalPacketCount(cmd), remark ?? "");
        }

        private static void AddCommandRow(DataGridView dgv, string[] csvRow)
        {
            if (csvRow == null || csvRow.Length < 2) return;
            string cmd = csvRow[0];
            string comments = csvRow[1];
            string remark = csvRow.Length >= 3 ? csvRow[2] : "";
            AddCommandRow(dgv, cmd, comments, remark);
        }

        private void DataGridView_AnyCellValueChanged(object sender, DataGridViewCellEventArgs e)
        {
            var dgv = sender as DataGridView;
            if (dgv == null || e.RowIndex < 0 || e.ColumnIndex != 0 || dgv.Columns.Count < 3) return;
            try
            {
                string rawCmd = dgv.Rows[e.RowIndex].Cells[0].Value != null ? dgv.Rows[e.RowIndex].Cells[0].Value.ToString() : "";
                dgv.Rows[e.RowIndex].Cells[2].Value = ExtractDecimalPacketCount(rawCmd);
            }
            catch { }
        }

        private void DataGridView_AnyCellDoubleClick(object sender, DataGridViewCellEventArgs e)
        {
            if (e.RowIndex >= 0)
            {
                Button3_Click(sender, EventArgs.Empty);
            }
        }

        public void addCommand(string command, string comments, string remark)
        {
            AddCommandRow(missingPacketDataGridView, command, comments, remark);
            tabControl1.SelectedTab = missingTabPage;
        }

        private void Button1_Click(object sender, EventArgs e)
        {
            OpenFileDialog ofd = new OpenFileDialog();
            ofd.Filter = "csv file(*.csv)|*.csv|all file(*.*)|*.*";
            ofd.FilterIndex = 1;
            ofd.Title = "Select command file";
            ofd.RestoreDirectory = true;
            ofd.CheckFileExists = true;

            if (ofd.ShowDialog() == DialogResult.OK)
            {
                Console.WriteLine(ofd.FileName);

                TextFieldParser parser = new TextFieldParser(ofd.FileName, Encoding.UTF8);
                parser.TextFieldType = FieldType.Delimited;
                parser.SetDelimiters(",");

                if (tabControl1.SelectedIndex == 0)
                {
                    dataGridView1.Rows.Clear();
                }
                else if (tabControl1.SelectedIndex == 1)
                {
                    dataGridView2.Rows.Clear();
                }
                else if (tabControl1.SelectedIndex == 2)
                {
                    dataGridView3.Rows.Clear();
                }
                else
                {
                    missingPacketDataGridView.Rows.Clear();
                }

                if (!parser.EndOfData) parser.ReadFields();
                while (!parser.EndOfData)
                {
                    string[] row = parser.ReadFields();
                    if (row == null || row.Length < 2 || string.IsNullOrWhiteSpace(row[0])) continue;

                    if (tabControl1.SelectedIndex == 0)
                    {
                        AddCommandRow(dataGridView1, row);
                    }
                    else if (tabControl1.SelectedIndex == 1)
                    {
                        AddCommandRow(dataGridView2, row);
                    }
                    else if (tabControl1.SelectedIndex == 2)
                    {
                        AddCommandRow(dataGridView3, row);
                    }
                    else
                    {
                        AddCommandRow(missingPacketDataGridView, row);
                    }
                }
            }
        }

        private static string FormatHexForMaskedBox(string rawHex)
        {
            if (string.IsNullOrWhiteSpace(rawHex)) return "";
            string clean = rawHex.Replace(" ", "").Replace("-", "").Trim().ToUpperInvariant();
            if (clean.Length == 26)
            {
                StringBuilder sb = new StringBuilder();
                for (int i = 0; i < 26; i += 2)
                {
                    if (i > 0) sb.Append(' ');
                    sb.Append(clean.Substring(i, 2));
                }
                return sb.ToString();
            }
            return rawHex;
        }

        private void SelectFromGrid(DataGridView dgv)
        {
            if (formMain == null || dgv.CurrentRow == null || dgv.CurrentRow.Cells[0].Value == null)
            {
                return;
            }
            string rawCmd = dgv.CurrentRow.Cells[0].Value.ToString();
            string comment = dgv.CurrentRow.Cells[1].Value != null ? dgv.CurrentRow.Cells[1].Value.ToString() : "";
            formMain.CommandString = FormatHexForMaskedBox(rawCmd);
            formMain.CommentsString = comment;

            if (dgv.CurrentCell != null && dgv.CurrentCell.RowIndex + 1 < dgv.Rows.Count)
            {
                dgv.CurrentCell = dgv.Rows[dgv.CurrentCell.RowIndex + 1].Cells[0];
            }
        }

        private void Button3_Click(object sender, EventArgs e)
        {
            if (formMain != null)
            {
                if (tabControl1.SelectedIndex == 0)
                {
                    SelectFromGrid(dataGridView1);
                }
                else if (tabControl1.SelectedIndex == 1)
                {
                    SelectFromGrid(dataGridView2);
                }
                else if (tabControl1.SelectedIndex == 2)
                {
                    SelectFromGrid(dataGridView3);
                }
                else
                {
                    SelectFromGrid(missingPacketDataGridView);
                }
            }
        }

        private void DataGridView1_CellContentDoubleClick(object sender, DataGridViewCellEventArgs e)
        {
            Button3_Click(sender, e);
        }

        private void Button2_Click(object sender, EventArgs e)
        {
            OpenFileDialog ofd = new OpenFileDialog();
            ofd.Filter = "csv file(*.csv)|*.csv|all file(*.*)|*.*";
            ofd.FilterIndex = 1;
            ofd.Title = "Select command file";
            ofd.RestoreDirectory = true;
            ofd.CheckFileExists = true;

            if (ofd.ShowDialog() == DialogResult.OK)
            {
                Console.WriteLine(ofd.FileName);

                TextFieldParser parser = new TextFieldParser(ofd.FileName, Encoding.UTF8);
                parser.TextFieldType = FieldType.Delimited;
                parser.SetDelimiters(",");

                if (!parser.EndOfData) parser.ReadFields();
                while (!parser.EndOfData)
                {
                    string[] row = parser.ReadFields();
                    if (row == null || row.Length < 2 || string.IsNullOrWhiteSpace(row[0])) continue;

                    if (tabControl1.SelectedIndex == 0)
                    {
                        AddCommandRow(dataGridView1, row);
                    }
                    else if (tabControl1.SelectedIndex == 1)
                    {
                        AddCommandRow(dataGridView2, row);
                    }
                    else if (tabControl1.SelectedIndex == 2)
                    {
                        AddCommandRow(dataGridView3, row);
                    }
                    else
                    {
                        AddCommandRow(missingPacketDataGridView, row);
                    }
                }
            }
        }

        private void CommandList_Load(object sender, EventArgs e)
        {
            tabPage1.Text = "OBC Commands (FM-1)";
            tabPage2.Text = "Mission Bus Commands (FM-2)";
            tabControl1.SelectedIndex = 0;

            PopulateObcAndMissionBusPages();
        }

        public static readonly Tuple<string, string, string>[] ObcCommands = new Tuple<string, string, string>[]
        {
            Tuple.Create("53011DD1F200F2000000000001", "Request Live HK Telemetry (HK_1 - 1 Pkt)", "OBC"),
            Tuple.Create("53011DD1F20000000000000005", "Download HK_1 (ADC1 & ADC2 @ 0x00000000 - 5 Pkts)", "FM-1"),
            Tuple.Create("53011DD1F30000020000000005", "Download HK_2 (Mag & Gyro @ 0x02000000 - 5 Pkts)", "FM-1"),
            Tuple.Create("53011DD2F80000040000000005", "Download ADCS Mode 1 (FM-1) (@ 0x04000000 - 5 Pkts)", "FM-1"),
            Tuple.Create("53011DD2FC0000042000000005", "Download ADCS Detumb Mode 2 (FM-1) (@ 0x04200000 - 5 Pkts)", "FM-1"),
            Tuple.Create("53011DD2F50000048000000045", "Download FM-1 CAM RGB (@ 0x04800000 - 69 Pkts)", "FM-1"),
            Tuple.Create("53011DD2F60000056000000045", "Download FM-1 CAM NIR (@ 0x05600000 - 69 Pkts)", "FM-1"),
            Tuple.Create("53011DD2F10000064000000005", "Download CAM Log (FM-1) (@ 0x06400000 - 5 Pkts)", "FM-1"),
            Tuple.Create("53011DD1F80000068000000005", "Download Seek_Pointer (@ 0x06800000 - 5 Pkts)", "FM-1"),
            Tuple.Create("53011DD2F7000006A000000005", "Download FM-1 EPDM (@ 0x06A00000 - 5 Pkts)", "FM-1"),
            Tuple.Create("53011DD1F80000072000000005", "Download DP-M MSN (@ 0x07200000 - 5 Pkts)", "FM-1"),
            Tuple.Create("53011DD1F4000007A000000005", "Download RSV_Table (@ 0x07A00000 - 5 Pkts)", "FM-1"),
            Tuple.Create("53011DD1F8000007C000000005", "Download Important Flags (@ 0x07C00000 - 5 Pkts)", "FM-1"),
            Tuple.Create("53011DD1F8000007E000000005", "Download All Partition File Size (@ 0x07E00000 - 5 Pkts)", "FM-1"),
            Tuple.Create("53011DD1F50000000000000001", "Ping Satellite Alive Check (PING -> ALIVE! PONG)", "OBC"),
            Tuple.Create("5302DFABD10000000000000000", "DPM ON (Enable Digipeater Mode)", "DPM"),
            Tuple.Create("5302FDBAD00000000000000000", "DPM OFF (Disable Digipeater Mode)", "DPM"),
            Tuple.Create("5309CC5EBD0000000000000000", "Run Camera Mission VGA (0xCE -> ADCS -> CAM)", "Camera"),
            Tuple.Create("530ACC5EBD0000000000000000", "Run Camera Mission QVGA (0xCA -> ADCS -> CAM)", "Camera"),
            Tuple.Create("53041ED3F30000000000000000", "Delete Cam Stored Data in Camera Payload (0xCD)", "Camera"),
            Tuple.Create("53041DD3F20000000000000000", "Fetch Camera Logs from Camera Payload (0xCB)", "Camera"),
            Tuple.Create("53041DD3F30100000000000000", "Fetch Pair of Cam Images from Camera (CC <idx> 00)", "Camera"),
            Tuple.Create("5303CC5EBD0000000000000000", "Run ADCS Mode 1 (Gyro+Mag only)", "ADCS"),
            Tuple.Create("5306CC5EBD0000000000000000", "Run ADCS Mode 2 (Detumbling EKF B-dot + 2 MTQ)", "ADCS"),
            Tuple.Create("5305CC5EBD0000000000000000", "Run EPDM-1min Mission", "EPDM"),
            Tuple.Create("5307CC5EBD0000000000000000", "Run EPDM-3min Mission", "EPDM"),
            Tuple.Create("5308CC5EBD0000000000000000", "Run EPDM-5min Mission", "EPDM"),
            Tuple.Create("5301FFDECF0000000000000000", "KILL SWITCH ENABLE", "OBC"),
            Tuple.Create("5301FFEDCF0000000000000000", "KILL SWITCH DISABLE", "OBC"),
            Tuple.Create("5301DEEFAA0000000000000000", "Antenna Deployment (3x/24h -> 3x8s Burn PA8+PA15)", "OBC"),
            Tuple.Create("5301DEEFAB0000000000000000", "Reset Antenna Deployment Flag (Both Flashes -> 0)", "OBC"),
            Tuple.Create("5301DEEFAC0000000000000000", "Set Antenna Deployment Flag (Internal & External Flash -> 1)", "OBC"),
            Tuple.Create("5301DFFE520000000000000000", "Satellite Reset (OBC + M0+)", "OBC"),
            Tuple.Create("5301FFBECC0000000000000000", "Clear FM-1 (HK_1 & HK_2)", "FM-1"),
            Tuple.Create("5301FFBEDD0000000000000000", "Clear FM-1 (CAM RGB & CAM NIR)", "FM-1"),
            Tuple.Create("53011ED2FC0000000000000000", "ERASE External Flash FM-1 (All Partitions)", "FM-1"),
            Tuple.Create("53011ED1F30000000000000000", "ERASE FM1 (OBC): HK-1", "FM-1"),
            Tuple.Create("53011ED1FA0000000000000000", "ERASE FM1 (OBC): HK-2", "FM-1"),
            Tuple.Create("53011ED1F10000000000000000", "ERASE FM1 (OBC): FLAG", "FM-1"),
            Tuple.Create("53011ED1F40000000000000000", "ERASE FM1 (OBC): RSV-TABLE", "FM-1"),
            Tuple.Create("53011ED1F00000000000000000", "ERASE FM1 (OBC): SEEK-POINTER", "FM-1"),
            Tuple.Create("53011ED2F10000000000000000", "ERASE FM1 (OBC): CAM-LOG", "FM-1"),
            Tuple.Create("53011ED2F50000000000000000", "ERASE FM1 (OBC): CAM-RGB", "FM-1"),
            Tuple.Create("53011ED2F60000000000000000", "ERASE FM1 (OBC): CAM-NIR", "FM-1"),
            Tuple.Create("53011ED2F70000000000000000", "ERASE FM1 (OBC): EPDM", "FM-1"),
            Tuple.Create("53011ED2F80000000000000000", "ERASE FM1 (OBC): ADCS", "FM-1"),
            Tuple.Create("53011ED2FB0000000000000000", "ERASE FM1 (OBC): DP-M", "FM-1"),
            Tuple.Create("53011CD3F30000000000000000", "COPY TO FM-2 (ADCS SPI3): HK-1", "OBC->FM2"),
            Tuple.Create("53011CD3FA0000000000000000", "COPY TO FM-2 (ADCS SPI3): HK-2", "OBC->FM2"),
            Tuple.Create("53011CD3F10000000000000000", "COPY TO FM-2 (ADCS SPI3): FLAG", "OBC->FM2"),
            Tuple.Create("53011CD3F40000000000000000", "COPY TO FM-2 (ADCS SPI3): RSV-TABLE", "OBC->FM2"),
            Tuple.Create("53011CD3F00000000000000000", "COPY TO FM-2 (ADCS SPI3): SEEK-POINTER", "OBC->FM2")
        };

        public static readonly Tuple<string, string, string>[] MissionBusCommands = new Tuple<string, string, string>[]
        {
            Tuple.Create("53011DD3F30000000000000005", "DOWNLOAD FM-2 (ADCS SPI3): HK-1", "FM-2"),
            Tuple.Create("53011DD3FA0000020000000005", "DOWNLOAD FM-2 (ADCS SPI3): HK-2", "FM-2"),
            Tuple.Create("53011DD4F80000040000000005", "Download ADCS Mode 1 (FM-2) (@ 0x04000000 - 5 Pkts)", "FM-2"),
            Tuple.Create("53011DD4FC0000042000000005", "Download ADCS Detumb Mode 2 (FM-2) (@ 0x04200000 - 5 Pkts)", "FM-2"),
            Tuple.Create("53011DD4F50000048000000045", "DOWNLOAD FM-2 (ADCS SPI3): CAM-RGB", "FM-2"),
            Tuple.Create("53011DD4F60000056000000045", "DOWNLOAD FM-2 (ADCS SPI3): CAM-NIR", "FM-2"),
            Tuple.Create("53011DD4F10000064000000005", "Download CAM Log (FM-2) (@ 0x06400000 - 5 Pkts)", "FM-2"),
            Tuple.Create("53011DD3F00000068000000005", "DOWNLOAD FM-2 (ADCS SPI3): SEEK-POINTER", "FM-2"),
            Tuple.Create("53011DD4F7000006A000000005", "DOWNLOAD FM-2 (ADCS SPI3): EPDM", "FM-2"),
            Tuple.Create("53011DD3F4000007A000000005", "DOWNLOAD FM-2 (ADCS SPI3): RSV-TABLE", "FM-2"),
            Tuple.Create("53011DD3F1000007C000000005", "DOWNLOAD FM-2 (ADCS SPI3): FLAG", "FM-2"),
            Tuple.Create("53011ED3F30000000000000000", "ERASE FM-2 (ADCS SPI3): HK-1", "FM-2"),
            Tuple.Create("53011ED3FA0000000000000000", "ERASE FM-2 (ADCS SPI3): HK-2", "FM-2"),
            Tuple.Create("53011ED3F10000000000000000", "ERASE FM-2 (ADCS SPI3): FLAG", "FM-2"),
            Tuple.Create("53011ED3F40000000000000000", "ERASE FM-2 (ADCS SPI3): RSV-TABLE", "FM-2"),
            Tuple.Create("53011ED3F00000000000000000", "ERASE FM-2 (ADCS SPI3): SEEK-POINTER", "FM-2"),
            Tuple.Create("53011ED4F50000000000000000", "ERASE FM-2 (ADCS SPI3): CAM-NIR", "FM-2"),
            Tuple.Create("53011ED4F60000000000000000", "ERASE FM-2 (ADCS SPI3): CAM-RGB", "FM-2"),
            Tuple.Create("53011ED4F70000000000000000", "ERASE FM-2 (ADCS SPI3): EPDM", "FM-2"),
            Tuple.Create("53011ED4F80000000000000000", "ERASE FM-2 (ADCS SPI3): ADCS", "FM-2"),
            Tuple.Create("53011ED4FB0000000000000000", "ERASE FM-2 (ADCS SPI3): DP-M", "FM-2"),
            Tuple.Create("53011ED4FC0000000000000000", "ERASE External Flash FM-2 (All Partitions)", "FM-2")
        };

        public static List<Tuple<string, string, string>> GetAllCommands()
        {
            var all = new List<Tuple<string, string, string>>(ObcCommands.Length + MissionBusCommands.Length);
            all.AddRange(ObcCommands);
            all.AddRange(MissionBusCommands);
            return all;
        }

        private void PopulateObcAndMissionBusPages()
        {
            dataGridView1.Rows.Clear();
            foreach (var c in ObcCommands)
            {
                AddCommandRow(dataGridView1, c.Item1, c.Item2, c.Item3);
            }

            dataGridView2.Rows.Clear();
            foreach (var c in MissionBusCommands)
            {
                AddCommandRow(dataGridView2, c.Item1, c.Item2, c.Item3);
            }
        }

        private void PopulateDefaultGsCommunicatorCommands()
        {
            dataGridView1.Rows.Clear();
            AddCommandRow(dataGridView1, "53011DD1F200F2000000000001", "Request Live HK Telemetry (HK1 - 1 Pkt)", "OBC");
            AddCommandRow(dataGridView1, "53011DD2F200F2000000000001", "Request HK2 Telemetry (Currents & Flags - 1 Pkt)", "OBC");
            AddCommandRow(dataGridView1, "53011DD1F200F2000000000005", "Download Stored HK Data (5 Pkts @ 128B)", "OBC");
            AddCommandRow(dataGridView1, "53011DD1F80000000000000005", "Request Flash Storage Telemetry (5 Chunks @ 128B)", "OBC");
            AddCommandRow(dataGridView1, "5304CC5EBE00D0000000000045", "Dummy Camera Capture to Flash (MSN+CAM -> ADCS / DC)", "Camera");
            AddCommandRow(dataGridView1, "5304CC5EBC0000000000000000", "Real Camera Capture to Flash (MSN+0xCA -> ADCS / CAMON)", "Camera");
            AddCommandRow(dataGridView1, "53011DD2F50000048000000045", "Camera RGB Data Downlink from Flash (0x04800000, 69 Pkts)", "Camera");
            AddCommandRow(dataGridView1, "53011DD2F60000058000000045", "Camera NIR Data Downlink from Flash (0x05800000, 69 Pkts)", "Camera");
            AddCommandRow(dataGridView1, "53011DD1F50000000000000001", "Ping Satellite Alive Check (PING -> ALIVE! PONG)", "OBC");
            AddCommandRow(dataGridView1, "5309CC5EBD0000000000000000", "Run Camera Mission VGA (0xCE -> ADCS -> CAM)", "Camera");
            AddCommandRow(dataGridView1, "530ACC5EBD0000000000000000", "Run Camera Mission QVGA (0xCA -> ADCS -> CAM)", "Camera");
            AddCommandRow(dataGridView1, "53041ED3F30000000000000000", "Delete Cam Stored Data in Camera Payload (0xCD)", "Camera");
            AddCommandRow(dataGridView1, "53041DD3F20000000000000000", "Fetch Camera Logs from Camera Payload (0xCB)", "Camera");
            AddCommandRow(dataGridView1, "53041DD3F30100000000000000", "Fetch Pair of Cam Images from Camera (CC <idx> 00)", "Camera");
            AddCommandRow(dataGridView1, "5303CC5EBD0000000000000000", "Run ADCS Mission (Instant)", "ADCS");
            AddCommandRow(dataGridView1, "5305CC5EBD0000000000000000", "Run EPDM Mission (Instant)", "EPDM");
            AddCommandRow(dataGridView1, "5301DEEFAA0000000000000000", "Antenna Deployment (Stop All 30m -> 10s Burn PA8+PA15 & Flag=1)", "OBC");
            AddCommandRow(dataGridView1, "5301DEEFAB0000000000000000", "Reset Antenna Deployment Flag (Both Flashes -> 0)", "OBC");
            AddCommandRow(dataGridView1, "5301DEEFAC0000000000000000", "Set Antenna Deployment Flag (Internal & External Flash -> 1)", "OBC");
            AddCommandRow(dataGridView1, "5301DFFE520000000000000000", "Satellite Reset (OBC + M0+)", "OBC");
            AddCommandRow(dataGridView1, "5303A053CF0000000000000001", "ADCS ON: Run ADCS Mission (Opcode A0 53 CF)", "ADCS");
            AddCommandRow(dataGridView1, "5305ECCFCF0000000000000001", "EPDM ON: Run EPDM Mission (Opcode EC CF CF)", "EPDM");
        }

        private void LoadCommandFile(string filePath)
        {
            dataGridView1.Rows.Clear();
            using (TextFieldParser parser = new TextFieldParser(filePath, Encoding.UTF8))
            {
                parser.TextFieldType = FieldType.Delimited;
                parser.SetDelimiters(",");
                if (!parser.EndOfData) parser.ReadFields(); // skip header
                while (!parser.EndOfData)
                {
                    string[] row = parser.ReadFields();
                    if (row != null && row.Length >= 2 && !string.IsNullOrWhiteSpace(row[0]))
                    {
                        AddCommandRow(dataGridView1, row);
                    }
                }
            }
        }

        private void button4_Click(object sender, EventArgs e)
        {
            if (tabControl1.SelectedIndex == 0)
            {
                dataGridView1.Rows.Clear();
            }
            else if (tabControl1.SelectedIndex == 1)
            {
                dataGridView2.Rows.Clear();
            }
            else if (tabControl1.SelectedIndex == 2)
            {
                dataGridView3.Rows.Clear();
            }
            else
            {
                missingPacketDataGridView.Rows.Clear();
            }
        }

        private void button2_Click_1(object sender, EventArgs e)
        {
            if (tabControl1.SelectedIndex == 0)
            {
                removeSelectedRows(dataGridView1);
            }
            else if (tabControl1.SelectedIndex == 1)
            {
                removeSelectedRows(dataGridView2);
            }
            else if (tabControl1.SelectedIndex == 2)
            {
                removeSelectedRows(dataGridView3);
            }
            else
            {
                removeSelectedRows(missingPacketDataGridView);
            }
        }

        private void removeSelectedRows(DataGridView dataGridView)
        {
            if (dataGridView.SelectedRows.Count > 0)
            {
                for (int i = dataGridView.SelectedRows.Count - 1; i >= 0; i--)
                {
                    var row = dataGridView.SelectedRows[i];
                    if (row.IsNewRow)
                    {
                        continue;
                    }
                    dataGridView.Rows.RemoveAt(row.Index);
                }
            }
            else
            {
                MessageBox.Show("Please select a row to remove.");
            }
        }
    }
}
