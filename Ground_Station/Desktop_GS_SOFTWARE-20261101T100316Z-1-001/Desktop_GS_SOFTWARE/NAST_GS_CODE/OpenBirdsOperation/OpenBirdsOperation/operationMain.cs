using System;
using System.Collections.Concurrent;
using System.Drawing;
using System.Collections.Generic;
using System.Globalization;
using System.Media;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;
using System.IO.Ports;
using System.IO;
using System.Text.RegularExpressions;
using One_Sgp4;
using Microsoft.VisualBasic.FileIO;
using OfficeOpenXml;
using System.Diagnostics;
using OfficeOpenXml.Style;

namespace OpenBirdsOperation
{
    public partial class operationMain : Form
    {

        public string CommandString
        {
            set
            {
                Command_HEX.Text = value;
                SyncQuickEditFieldsFromCommandHex(true);
            }
            get
            {
                return Command_HEX.Text;
            }
        }

        public string CommentsString
        {
            set
            {
                Comments.Text = value;
            }
            get
            {
                return Comments.Text;
            }
        }

        public sendDialogDigipeaterCMD digipeaterWindow;
        public inputDialogBeacon inputDialogBeacon;
        public inputDialogHK inputDialogHK;
        public inputDialogCamera inputDialogCamera;
        public inputDialogCameraLog inputDialogCameraLog;
        public inputDialogADCS inputDialogADCS;
        public inputDialogEPDM inputDialogEPDM;
        public inputDialogDigipeater inputDialogDigipeater;
        public inputDialogLOG inputDialogLOG;
        public inputDialogCW inputDialogCW;
        private Button btn_camera_log_decoder;
        private StringBuilder cwSerialLineBuffer = new StringBuilder();
        private readonly object serialReadLock = new object();
        private List<string> cwHistoryLines = new List<string>();
        private List<string> hkHistoryLines = new List<string>();
        private List<string> camHistoryLines = new List<string>();
        private List<string> camLogHistoryLines = new List<string>();
        private List<string> epdmHistoryLines = new List<string>();
        private List<string> adcsHistoryLines = new List<string>();
        private ulong lastFlashAddr = 0;
        private ulong activeCamStartAddr = 0x04800000UL;
        private string dlMissionName = "";
        private int dlTotalPkts = 0;
        private ulong dlTransferStartAddr = 0;
        private readonly HashSet<int> dlReceivedPkts = new HashSet<int>();
        private readonly HashSet<int> dlLoggedMissingPkts = new HashSet<int>();
        private string cwAccumMain = "";

        public readonly GsExcelLogger sessionExcelLogger = new GsExcelLogger();
        private System.Windows.Forms.Timer autoSaveExcelTimer;
        private volatile bool autoSaveDirty = false;
        private volatile bool autoSaveInProgress = false;
        private string autoSaveSessionFolder = null;
        private bool syncingCmdFields = false;
        private CheckBox chkRsvAfterTime;
        private TextBox txtRsvTime;
        private Label lblRsvHexPreview;
        private ComboBox cmbRsvPreset;
        private uint lastRsvTimeSec = 60u;
        private System.Windows.Forms.Timer rsvClockTimer;
        private bool rsvScheduledActive = false;
        private DateTime rsvScheduledRunAt = DateTime.MinValue;
        private Label lblUlFreqTitle;
        private Label lblDlFreqTitle;
        private TextBox txtUlFreqMHz;
        private TextBox txtDlFreqMHz;
        private Button btnApplyFreq;
        private Button btnThemeToggle;
        private bool isDarkTheme = false;
        public static bool IsDarkThemeActive { get; private set; } = false;
        private Image cachedWorldMapDark = null;
        private Image cachedWorldMapLight = null;
        private static Image cachedDecoderBgDark = null;
        private static Image cachedDecoderBgLight = null;
        private Panel pnlHeaderTicker;
        private Image cachedTickerLight = null;
        private Image cachedTickerDark = null;
        private Image activeTickerImg = null;
        private int tickerOffsetPx = 0;
        private System.Windows.Forms.Timer tickerTimer;
        private Button btnCwSoundToggle;
        private ComboBox cmbSoundProfile;
        private ComboBox cmbAckSound;
        private ComboBox cmbNackSound;
        private ComboBox cmbQuickCommand;
        private List<Tuple<string, string, string>> quickCommandEntries;
        private RadioButton rbDummyMode;
        private RadioButton rbMorseMode;
        private bool isDummyRadioMode = false;
        private bool isMorseRadioMode = false;
        private volatile bool cwSoundEnabled = true;
        private volatile int selectedSoundProfile = 0; // 0:Morse+Chime, 1:Soft Beep, 2:High Ping, 3:Radio Bell, 4:CW Only, 5:GMSK Only
        private volatile int selectedAckSound = 0;
        private volatile int selectedNackSound = 0;
        private DateTime lastGmskSoundUtc = DateTime.MinValue;
        private DateTime lastAckSoundUtc = DateTime.MinValue;
        private DateTime lastNackSoundUtc = DateTime.MinValue;
        private int ackReceivedCount = 0;
        private int nackReceivedCount = 0;
        private int curDownloadRxPkts = 0;
        private int curDownloadTotalPkts = 0;
        private int curDownloadLostPkts = 0;
        private Label lblCurrentPktStats;
        private DateTime lastAckCountUtc = DateTime.MinValue;
        private DateTime lastNackCountUtc = DateTime.MinValue;
        private readonly ConcurrentQueue<string> cwSoundQueue = new ConcurrentQueue<string>();
        private readonly AutoResetEvent cwSoundSignal = new AutoResetEvent(false);
        private Thread cwSoundThread = null;
        private DateTime lastCwCharSoundUtc = DateTime.MinValue;

        private const uint PacketByteStride = 128u; // 0x80 bytes per flash/camera packet

        private static readonly Tuple<string, uint, uint>[] AddressPresets = new Tuple<string, uint, uint>[]
        {
            Tuple.Create("Custom", 0xFFFFFFFFu, 0u),
            Tuple.Create("HK_1 (00000000)", 0x00000000u, 32u * 1024u * 1024u),
            Tuple.Create("HK_2 (02000000)", 0x02000000u, 32u * 1024u * 1024u),
            Tuple.Create("ADCS (04000000)", 0x04000000u,  2u * 1024u * 1024u),
            Tuple.Create("ADCS_MTQ (04200000)", 0x04200000u,  6u * 1024u * 1024u),
            Tuple.Create("CAM_RGB (04800000)", 0x04800000u, 14u * 1024u * 1024u),
            Tuple.Create("CAM_NIR (05600000)", 0x05600000u, 14u * 1024u * 1024u),
            Tuple.Create("CAM_LOG (06400000)", 0x06400000u,  4u * 1024u * 1024u),
            Tuple.Create("Seek_Ptr (06800000)", 0x06800000u,  2u * 1024u * 1024u),
            Tuple.Create("EPDM (06A00000)", 0x06A00000u,  8u * 1024u * 1024u),
            Tuple.Create("DP_M (07200000)", 0x07200000u,  8u * 1024u * 1024u),
            Tuple.Create("RSV (07A00000)",  0x07A00000u,  2u * 1024u * 1024u),
            Tuple.Create("Flags (07C00000)",0x07C00000u,  2u * 1024u * 1024u),
            Tuple.Create("Size (07E00000)", 0x07E00000u,  2u * 1024u * 1024u)
        };

        public static uint ComputeStartAddressFromSkip(uint baseAddr, uint skipPackets)
        {
            return baseAddr + (skipPackets * PacketByteStride);
        }

        private static Image LoadOrgHeaderBannerImage()
        {
            try
            {
                var asm = System.Reflection.Assembly.GetExecutingAssembly();
                using (Stream st = asm.GetManifestResourceStream("OpenBirdsOperation.apn_header_banner.png"))
                {
                    if (st != null)
                    {
                        using (var img = Image.FromStream(st))
                        {
                            return new Bitmap(img);
                        }
                    }
                }
            }
            catch { }
            try
            {
                string diskPath = FindRepoDataFile("OpenBirdsOperation/OpenBirdsOperation/apn_header_banner.png", "apn_header_banner.png");
                if (!string.IsNullOrEmpty(diskPath) && File.Exists(diskPath))
                {
                    return Image.FromFile(diskPath);
                }
            }
            catch { }
            return null;
        }

        private SerialPort TncPort = new SerialPort();
        private SerialPort RadioPort = new SerialPort();
        private SerialPort RotatorPort = new SerialPort();

        private bool TncPortConnected = false;
        private PlutoSdrLink plutoSdrLink = null;
        private bool plutoSdrConnected = false;
        private bool RadioPortConnected = false;
        private bool RotatorPortConnected = false;
        private bool ReceivedDataKissFrameFlag = false;

        int receivedPacketNumber = 0;
        private int pingSentCount = 0;
        private int pongReceivedCount = 0;
        private DateTime lastPongUtc = DateTime.MinValue;

        public commandList commandList;

        public string rootPath;
        public DateTime dtAppStart = DateTime.Now;
        public string savingRootPath;
        public string tlePath;
        public string freqPath;

        public double latitude, longitude, height;

        public double ulFreq, dlFreq;
        public double cwFreq;

        public int civAddress;

        public double range;
        public double elevation, azimuth;

        public string call_sign;

        public static string FindRepoDataFile(params string[] relativeCandidates)
        {
            var seedDirs = new List<string>();
            try { seedDirs.Add(AppDomain.CurrentDomain.BaseDirectory); } catch { }
            try { seedDirs.Add(Path.GetDirectoryName(Application.ExecutablePath)); } catch { }
            try { seedDirs.Add(Directory.GetCurrentDirectory()); } catch { }

            var searchRoots = new List<string>();
            foreach (var seed in seedDirs)
            {
                if (string.IsNullOrEmpty(seed)) continue;
                string cur = seed;
                for (int depth = 0; depth <= 6 && !string.IsNullOrEmpty(cur); depth++)
                {
                    if (!searchRoots.Contains(cur)) searchRoots.Add(cur);
                    try
                    {
                        var parent = Directory.GetParent(cur);
                        cur = parent != null ? parent.FullName : null;
                    }
                    catch { cur = null; }
                }
            }

            string[] prefixes = new string[] {
                "",
                "NAST_GS_CODE/",
                "Desktop_GS_SOFTWARE/NAST_GS_CODE/",
                "Desktop_GS_SOFTWARE-20261101T100316Z-1-001/Desktop_GS_SOFTWARE/NAST_GS_CODE/",
                "Ground_Station/Desktop_GS_SOFTWARE-20261101T100316Z-1-001/Desktop_GS_SOFTWARE/NAST_GS_CODE/"
            };

            foreach (var root in searchRoots)
            {
                foreach (var rel in relativeCandidates)
                {
                    if (string.IsNullOrEmpty(rel)) continue;
                    string cleanRel = rel.Replace('\\', '/');
                    while (cleanRel.StartsWith("../")) cleanRel = cleanRel.Substring(3);
                    while (cleanRel.StartsWith("./")) cleanRel = cleanRel.Substring(2);

                    foreach (var pfx in prefixes)
                    {
                        try
                        {
                            string candidate = Path.GetFullPath(Path.Combine(root, (pfx + cleanRel).Replace('/', Path.DirectorySeparatorChar)));
                            if (File.Exists(candidate)) return candidate;
                        }
                        catch { }
                    }
                }
            }
            return null;
        }

        public static string ResolveStorageDir(string subFolder)
        {
            try
            {
                string tle = FindRepoDataFile("Utils/TLE/TLE.txt");
                string baseStorage = null;
                if (!string.IsNullOrEmpty(tle))
                {
                    // tle is at .../Desktop_GS_SOFTWARE/NAST_GS_CODE/Utils/TLE/TLE.txt
                    DirectoryInfo d = Directory.GetParent(tle); // TLE
                    if (d != null) d = d.Parent; // Utils
                    if (d != null) d = d.Parent; // NAST_GS_CODE
                    if (d != null && d.Parent != null)
                    {
                        baseStorage = Path.Combine(d.Parent.FullName, "Storage");
                    }
                }
                if (string.IsNullOrEmpty(baseStorage))
                {
                    baseStorage = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "Storage");
                }
                string full = string.IsNullOrEmpty(subFolder)
                    ? baseStorage
                    : Path.Combine(baseStorage, subFolder.Replace('\\', Path.DirectorySeparatorChar).Replace('/', Path.DirectorySeparatorChar));
                if (!Directory.Exists(full))
                {
                    Directory.CreateDirectory(full);
                }
                return full;
            }
            catch
            {
                string fallback = Path.Combine(Path.GetTempPath(), "OpenBirdsOperation_Storage", subFolder ?? "");
                try { Directory.CreateDirectory(fallback); } catch { }
                return fallback;
            }
        }

        List<Tle> tleList;

        Tle selectedTle;

        System.Windows.Forms.Timer trackingTimer;
        System.Windows.Forms.Timer serialPollTimer;
        private bool isPollingSerial = false;

        bool uplinkFlag = false;

        int freqAddjustValue = 0;

        double azHomeValue;
        double elHomeValue;

        string satFolderName = "LOG_DETAILS";

        private bool _telemetryFlag = true;  // Backing field

        private bool _digipeaterFlag = false;  // Backing field

        public bool TELEMETRY_FLAG
        {
            set
            {
                _telemetryFlag = value;
            }
            get
            {
                return _telemetryFlag;
            }
        }

        public bool DIGIPEATER_FLAG
        {
            set
            {
                _digipeaterFlag = value;
            }
            get
            {
                return _digipeaterFlag;

            }

        }

        public RadioButton FmData
        {
            set
            {
                FmdRadioButton = value;
            }
            get
            {
                return FmdRadioButton;
            }
        }

        private void prosistelRotatorCommand(double azimuth, double elevation)
        {

            if (!RotatorPort.IsOpen)
            {
                return;
            }

            if (elevation < 0)
            {
                elevation = 0;
            }

            byte[] rotatorCMD = new byte[16];

            //azimuth
            rotatorCMD[0] = 0x02;
            rotatorCMD[1] = Convert.ToByte('A');    //azimuth
            rotatorCMD[2] = Convert.ToByte('G');    //GOTO command
            rotatorCMD[3] = Convert.ToByte((int)(azimuth / 100) % 10 + '0');
            rotatorCMD[4] = Convert.ToByte((int)(azimuth / 10) % 10 + '0');
            rotatorCMD[5] = Convert.ToByte((int)(azimuth / 1) % 10 + '0');
            rotatorCMD[6] = Convert.ToByte((int)(azimuth * 10) % 10 + '0');
            rotatorCMD[7] = 0x0D;

            //elevation
            rotatorCMD[8] = 0x02;
            rotatorCMD[9] = Convert.ToByte('B');    //azimuth
            rotatorCMD[10] = Convert.ToByte('G');    //GOTO command
            rotatorCMD[11] = Convert.ToByte((int)(elevation / 100) % 10 + '0');
            rotatorCMD[12] = Convert.ToByte((int)(elevation / 10) % 10 + '0');
            rotatorCMD[13] = Convert.ToByte((int)(elevation / 1) % 10 + '0');
            rotatorCMD[14] = Convert.ToByte((int)(elevation * 10) % 10 + '0');
            rotatorCMD[15] = 0x0D;

            //            Console.WriteLine(System.Text.Encoding.Default.GetString(rotatorCMD));

            RotatorPort.Write(rotatorCMD, 0, rotatorCMD.Length);

        }

        string rotatorCMDhist = "";
        private void yaesuRotatorCommand(double azimuth, double elevation)
        {
            if (!RotatorPort.IsOpen)
            {
                return;
            }

            if (elevation < 0)
            {
                elevation = 0;
            }
            byte[] rotatorCMD = new byte[9];

            rotatorCMD[0] = Convert.ToByte('W');    //set both angle
            rotatorCMD[1] = Convert.ToByte((int)(azimuth / 100) % 10 + '0');
            rotatorCMD[2] = Convert.ToByte((int)(azimuth / 10) % 10 + '0');
            rotatorCMD[3] = Convert.ToByte((int)(azimuth / 1) % 10 + '0');
            rotatorCMD[4] = Convert.ToByte(' ');
            rotatorCMD[5] = Convert.ToByte((int)(elevation / 100) % 10 + '0');
            rotatorCMD[6] = Convert.ToByte((int)(elevation / 10) % 10 + '0');
            rotatorCMD[7] = Convert.ToByte((int)(elevation / 1) % 10 + '0');
            rotatorCMD[8] = 0x0D;

            if (Encoding.GetEncoding("ascii").GetString(rotatorCMD) != rotatorCMDhist)
            {     //if the CMD is not same to before sending
                RotatorPort.Write(rotatorCMD, 0, rotatorCMD.Length);
                rotatorCMDhist = Encoding.GetEncoding("ascii").GetString(rotatorCMD);
                Console.WriteLine(rotatorCMDhist);
            }
        }

        private void setSatelliteComboList()
        {
            if (string.IsNullOrEmpty(tlePath) || !System.IO.File.Exists(tlePath))
            {
                tlePath = FindRepoDataFile("Utils/TLE/TLE.txt") ?? tlePath;
            }
            if (string.IsNullOrEmpty(freqPath) || !System.IO.File.Exists(freqPath))
            {
                freqPath = FindRepoDataFile("Utils/frequency_list/FreqList.csv") ?? freqPath;
            }

            //Parse tle from file
            if (string.IsNullOrEmpty(tlePath) || !System.IO.File.Exists(tlePath))
            {
                Console.WriteLine("Warning: TLE file not found at startup.");
                return;
            }

            try
            {
                tleList = ParserTLE.ParseFile(tlePath);
                SatelliteNameComboBox.Items.Clear();
                SatelliteNameComboBoxSub.Items.Clear();

                foreach (var tle in tleList)
                {
                    if (string.IsNullOrEmpty(freqPath) || !System.IO.File.Exists(freqPath))
                    {
                        SatelliteNameComboBox.Items.Add(tle.getNoradID());
                        SatelliteNameComboBoxSub.Items.Add(tle.getNoradID());
                    }
                    else
                    {
                        using (var parser = new TextFieldParser(freqPath))
                        {
                            parser.Delimiters = new string[] { "," };
                            while (!parser.EndOfData)
                            {
                                var fields = parser.ReadFields();
                                if (fields != null && fields.Length >= 2 && fields[1] == tle.getNoradID())
                                {
                                    SatelliteNameComboBox.Items.Add(fields[0]);
                                    SatelliteNameComboBoxSub.Items.Add(fields[0]);
                                    break;
                                }
                            }
                        }
                    }
                }

                if (SatelliteNameComboBox.Items.Count > 0 && SatelliteNameComboBox.SelectedIndex < 0)
                {
                    SatelliteNameComboBox.SelectedIndex = 0;
                }
            }
            catch (Exception ex)
            {
                Console.WriteLine("Warning: Failed to parse TLE/FreqList: " + ex.Message);
            }
        }

        private void updateSavingPath()
        {
            try
            {
                string cfgPath = null;
                try { cfgPath = Properties.Settings.Default.savingPath; } catch { }
                if (string.IsNullOrEmpty(cfgPath) || cfgPath.StartsWith(".."))
                {
                    rootPath = ResolveStorageDir("LOG_DETAILS");
                }
                else
                {
                    rootPath = cfgPath.Replace('\\', Path.DirectorySeparatorChar);
                }
                savingRootPath = rootPath;
                if (!Directory.Exists(savingRootPath))
                {
                    Directory.CreateDirectory(savingRootPath);
                }
            }
            catch
            {
                savingRootPath = ResolveStorageDir("LOG_DETAILS");
                rootPath = savingRootPath;
            }
        }

        public MaskedTextBox TextBoxCallSign
        {
            get { return mTCallSign; }
        }

        public operationMain()
        {
            InitializeComponent();
            this.ClientSize = new System.Drawing.Size(1024, 743);
            this.Text = "अन्तरिक्ष प्रतिष्ठान नेपाल | Antarikchya Pratisthan Nepal - GS";
            try
            {
                string logoPath = FindRepoDataFile("Images/apn_logo.png", "antarikshya_logo.png");
                if (!string.IsNullOrEmpty(logoPath) && File.Exists(logoPath))
                {
                    pictureBox1.Image = Image.FromFile(logoPath);
                }
                string flagPath = FindRepoDataFile("Images/Nepal_FLAG.png", "nepal_flag_hq.png", "nepal_flag.png");
                if (!string.IsNullOrEmpty(flagPath) && File.Exists(flagPath))
                {
                    pictureBox2.Image = Image.FromFile(flagPath);
                }
            }
            catch { }

            TncPort.DataReceived += new SerialDataReceivedEventHandler(DataReceived); //DataReceived is the event handler
            commandList = new commandList();
            commandList.formMain = this;
            commandList.Show();

            updateSavingPath();

        }
        private static List<string> GetAvailableSerialPorts()
        {
            List<string> raw = new List<string>();
            try
            {
                foreach (string p in SerialPort.GetPortNames())
                {
                    if (!string.IsNullOrWhiteSpace(p) && !raw.Contains(p))
                    {
                        raw.Add(p);
                    }
                }
            }
            catch { }

            // Mono on Linux often omits /dev/ttyACM* (STM32 NUCLEO ST-LINK VCP) from SerialPort.GetPortNames()
            if (Environment.OSVersion.Platform == PlatformID.Unix ||
                Environment.OSVersion.Platform == PlatformID.MacOSX)
            {
                try
                {
                    if (Directory.Exists("/dev"))
                    {
                        string[] patterns = { "ttyACM*", "ttyUSB*", "cu.usbmodem*", "cu.usbserial*" };
                        foreach (string pat in patterns)
                        {
                            string[] devs = Directory.GetFiles("/dev", pat);
                            Array.Sort(devs, StringComparer.OrdinalIgnoreCase);
                            foreach (string d in devs)
                            {
                                if (!raw.Contains(d))
                                {
                                    raw.Add(d);
                                }
                            }
                        }
                    }
                }
                catch { }
            }

            List<string> ordered = new List<string>();
            foreach (string p in raw)
            {
                if (p.IndexOf("ttyACM", StringComparison.OrdinalIgnoreCase) >= 0 ||
                    p.IndexOf("ttyUSB", StringComparison.OrdinalIgnoreCase) >= 0 ||
                    p.IndexOf("usbmodem", StringComparison.OrdinalIgnoreCase) >= 0 ||
                    p.IndexOf("usbserial", StringComparison.OrdinalIgnoreCase) >= 0 ||
                    p.StartsWith("COM", StringComparison.OrdinalIgnoreCase))
                {
                    if (!ordered.Contains(p)) ordered.Add(p);
                }
            }
            foreach (string p in raw)
            {
                if (!ordered.Contains(p)) ordered.Add(p);
            }
            return ordered;
        }

        private void MainForm_Load(object sender, EventArgs e)
        {
            //When program is loaded all components related COM port are disenable.
            TncPortComboBox.Enabled = false;
            RadioPortComboBox.Enabled = false;
            TncConnectButton.Enabled = false;
            RadioConnectButton.Enabled = false;
            //            TransmitButton.Enabled = false;       test
            CwRadioButton.Enabled = false;
            FmdRadioButton.Enabled = false;

            TncBaudComboBox.Enabled = false;
            RadioBaudComboBox.Enabled = false;

            RotatorPortComboBox.Enabled = false;
            RotatorConnectButton.Enabled = false;
            RotatorBaudComboBox.Enabled = false;

            savingFolderPathTextBox.Text = savingRootPath;
            SaveReceiveDataButton.Enabled = false;

            //Add port list into each COM port ComboBox (prioritize STM32 NUCLEO ttyACM / ttyUSB / COM serial ports)
            List<string> ports = GetAvailableSerialPorts();
            TncPortComboBox.Items.Add(PlutoSdrLink.DisplayPortName);
            foreach (string port in ports)
            {
                TncPortComboBox.Items.Add(port);
                RadioPortComboBox.Items.Add(port);
                RotatorPortComboBox.Items.Add(port);
            }

            TncPortComboBox.Enabled = true;
            TncConnectButton.Enabled = true;
            TncBaudComboBox.Enabled = true;
            if (TncBaudComboBox.Items.Contains("115200"))
            {
                TncBaudComboBox.SelectedItem = "115200";
                TncBaudComboBox.Text = "115200";
            }
            if (RadioBaudComboBox.Items.Count > 0)
            {
                RadioBaudComboBox.SelectedIndex = 0;
            }

            RadioPortComboBox.Enabled = true;
            RadioConnectButton.Enabled = true;
            RadioBaudComboBox.Enabled = true;

            RotatorPortComboBox.Enabled = true;
            RotatorConnectButton.Enabled = true;
            RotatorBaudComboBox.Enabled = true;

            if (TncPortComboBox.Items.Count >= 1)
            {
                TncPortComboBox.SelectedIndex = 0;
            }

            if (RadioPortComboBox.Items.Count >= 2)
            {
                RadioPortComboBox.SelectedIndex = 1;
            }

            if (RotatorPortComboBox.Items.Count >= 3)
            {
                RotatorPortComboBox.SelectedIndex = 2;
            }

            if (radioModelComboBox.Items.Count > 0)
            {
                radioModelComboBox.SelectedIndex = 0;
            }
            try
            {
                if (0 <= Properties.Settings.Default.rotatorModel &&
                    Properties.Settings.Default.rotatorModel < rotatorModelComboBox.Items.Count)
                {
                    rotatorModelComboBox.SelectedIndex = Properties.Settings.Default.rotatorModel;
                }
                else if (rotatorModelComboBox.Items.Count > 0)
                {
                    rotatorModelComboBox.SelectedIndex = 0;
                }
            }
            catch { }

            try { tlePath = Properties.Settings.Default.tlePath; } catch { }
            if (string.IsNullOrEmpty(tlePath) || !File.Exists(tlePath))
            {
                tlePath = FindRepoDataFile("Utils/TLE/TLE.txt") ?? "";
            }
            tlePathTextBox.Text = tlePath;

            try { freqPath = Properties.Settings.Default.freqPath; } catch { }
            if (string.IsNullOrEmpty(freqPath) || !File.Exists(freqPath))
            {
                freqPath = FindRepoDataFile("Utils/frequency_list/FreqList.csv") ?? "";
            }
            freqPathTextBox.Text = freqPath;

            SatelliteNameComboBox.Enabled = true;
            setSatelliteComboList();

            try
            {
                latitude = Properties.Settings.Default.latitude;
                longitude = Properties.Settings.Default.longitude;
                height = Properties.Settings.Default.height;
            }
            catch { }

            latitudeTextBox.Text = latitude.ToString("0.0000", CultureInfo.InvariantCulture);
            longitudeTextBox.Text = longitude.ToString("0.0000", CultureInfo.InvariantCulture);
            heightTextBox.Text = height.ToString("0.0", CultureInfo.InvariantCulture);

            try
            {
                civAddress = Properties.Settings.Default.CIVaddress;
            }
            catch { civAddress = 124; }
            civAddressTextBox.Text = civAddress.ToString("X00");

            try
            {
                if (picOrgBanner != null)
                {
                    Image bannerImg = LoadOrgHeaderBannerImage();
                    if (bannerImg != null)
                    {
                        picOrgBanner.Image = bannerImg;
                    }
                }
            }
            catch { }

            trackingCheckBox.Checked = false;
            frequencyAddjustValueLavel.Text = freqAddjustValue.ToString(CultureInfo.InvariantCulture);

            trackingTimer = new System.Windows.Forms.Timer();
            trackingTimer.Interval = 100;   //every 0.1sec
            trackingTimer.Tick += satTracking;
            trackingTimer.Enabled = true;

            serialPollTimer = new System.Windows.Forms.Timer();
            serialPollTimer.Interval = 40;  // 40ms poll for Mono Linux SerialPort
            serialPollTimer.Tick += SerialPollTimer_Tick;
            serialPollTimer.Enabled = true;

            autoSaveExcelTimer = new System.Windows.Forms.Timer();
            autoSaveExcelTimer.Interval = 1000;  // Fast 1s real-time auto-save when new packets arrive
            autoSaveExcelTimer.Tick += AutoSaveExcelTimer_Tick;
            autoSaveExcelTimer.Enabled = true;

            try
            {
                azHomeValue = Properties.Settings.Default.azHome;
                elHomeValue = Properties.Settings.Default.elHome;
            }
            catch { azHomeValue = 100; elHomeValue = 90; }

            azHomeTextBox.Text = azHomeValue.ToString("0.0", CultureInfo.InvariantCulture);
            elHomeTextBox.Text = elHomeValue.ToString("0.0", CultureInfo.InvariantCulture);

            mTCallSign.Enabled = false;
            try { call_sign = Properties.Settings.Default.callsign ?? ""; } catch { call_sign = ""; }
            mTCallSign.Text = call_sign;

            TransmitButton.Enabled = false;
            if (FmdRadioButton != null) FmdRadioButton.Enabled = true;
            if (CwRadioButton != null) CwRadioButton.Enabled = true;
            if (cmbAddrPreset != null && cmbAddrPreset.Items.Count > 0)
            {
                cmbAddrPreset.SelectedIndex = 0;
            }
            InitReservationTimeControls();
            InitFrequencyAndThemeControls();
            InitCameraLogDecoderButton();
            SyncQuickEditFieldsFromCommandHex(true);

            // Replace ARDC logo with S2S-2 logo
            try
            {
                if (pictureBox3 != null)
                {
                    string[] logoCandidates = new[]
                    {
                        Path.Combine(Application.StartupPath, "Images", "s2s_logo.png"),
                        Path.Combine(Application.StartupPath, "OpenBirdsOperation", "Images", "s2s_logo.png"),
                        Path.Combine(Application.StartupPath, "..", "..", "Images", "s2s_logo.png"),
                        Path.Combine(Application.StartupPath, "..", "..", "..", "Images", "s2s_logo.png")
                    };
                    Image s2sImg = null;
                    foreach (string p in logoCandidates)
                    {
                        if (File.Exists(p))
                        {
                            s2sImg = Image.FromFile(p);
                            break;
                        }
                    }
                    pictureBox3.Image = s2sImg;
                    pictureBox3.InitialImage = s2sImg;
                    pictureBox3.SizeMode = PictureBoxSizeMode.Zoom;
                }
            }
            catch { }

            try
            {
                string folderPathAddr = ResolveStorageDir("ADDRESS_DETAILS");
                string fileNameAddr = "Address_Data.xlsx";
                string absolutePathAddr = System.IO.Path.Combine(folderPathAddr, fileNameAddr);

                ExcelPackage.LicenseContext = OfficeOpenXml.LicenseContext.NonCommercial;

                if (!File.Exists(absolutePathAddr))
                {
                    using (var package = new ExcelPackage(new FileInfo(absolutePathAddr)))
                    {
                        var worksheet = package.Workbook.Worksheets.Add("Address_Information");

                        worksheet.Cells["A1:D1"].Merge = true;
                        worksheet.Cells["A1:D1"].Style.HorizontalAlignment = OfficeOpenXml.Style.ExcelHorizontalAlignment.Center;
                        worksheet.Cells["A1:D1"].Style.VerticalAlignment = OfficeOpenXml.Style.ExcelVerticalAlignment.Center;
                        worksheet.Cells[1, 1].Value = "HK Data";

                        worksheet.Cells["F1:I1"].Merge = true;
                        worksheet.Cells["F1:I1"].Style.HorizontalAlignment = OfficeOpenXml.Style.ExcelHorizontalAlignment.Center;
                        worksheet.Cells["F1:I1"].Style.VerticalAlignment = OfficeOpenXml.Style.ExcelVerticalAlignment.Center;
                        worksheet.Cells[1, 6].Value = "ADCS";

                        worksheet.Cells["K1:N1"].Merge = true;
                        worksheet.Cells["K1:N1"].Style.HorizontalAlignment = OfficeOpenXml.Style.ExcelHorizontalAlignment.Center;
                        worksheet.Cells["K1:N1"].Style.VerticalAlignment = OfficeOpenXml.Style.ExcelVerticalAlignment.Center;
                        worksheet.Cells[1, 11].Value = "Camera";

                        worksheet.Cells["P1:S1"].Merge = true;
                        worksheet.Cells["P1:S1"].Style.HorizontalAlignment = OfficeOpenXml.Style.ExcelHorizontalAlignment.Center;
                        worksheet.Cells["P1:S1"].Style.VerticalAlignment = OfficeOpenXml.Style.ExcelVerticalAlignment.Center;
                        worksheet.Cells[1, 16].Value = "EPDM";

                        worksheet.Cells["U1:X1"].Merge = true;
                        worksheet.Cells["U1:X1"].Style.HorizontalAlignment = OfficeOpenXml.Style.ExcelHorizontalAlignment.Center;
                        worksheet.Cells["U1:X1"].Style.VerticalAlignment = OfficeOpenXml.Style.ExcelVerticalAlignment.Center;
                        worksheet.Cells[1, 21].Value = "Digipeater";

                        worksheet.Cells[2, 1].Value = "SN";
                        worksheet.Cells[2, 2].Value = "Time Stamp";
                        worksheet.Cells[2, 3].Value = "Command";
                        worksheet.Cells[2, 4].Value = "No of Packets";

                        worksheet.Cells[2, 6].Value = "SN";
                        worksheet.Cells[2, 7].Value = "Time Stamp";
                        worksheet.Cells[2, 8].Value = "Command";
                        worksheet.Cells[2, 9].Value = "No of Packets";

                        worksheet.Cells[2, 11].Value = "SN";
                        worksheet.Cells[2, 12].Value = "Time Stamp";
                        worksheet.Cells[2, 13].Value = "Command";
                        worksheet.Cells[2, 14].Value = "No of Packets";

                        worksheet.Cells[2, 16].Value = "SN";
                        worksheet.Cells[2, 17].Value = "Time Stamp";
                        worksheet.Cells[2, 18].Value = "Command";
                        worksheet.Cells[2, 19].Value = "No of Packets";

                        worksheet.Cells[2, 21].Value = "SN";
                        worksheet.Cells[2, 22].Value = "Time Stamp";
                        worksheet.Cells[2, 23].Value = "Command";
                        worksheet.Cells[2, 24].Value = "No of Packets";

                        worksheet.Row(1).Style.Font.Bold = true;
                        worksheet.Row(2).Style.Font.Bold = true;

                        package.Save();
                    }
                }
            }
            catch (Exception ex)
            {
                Console.WriteLine("Info: Address_Data.xlsx init skipped: " + ex.Message);
            }

            // Auto-connect to Ground Station USB UART (/dev/ttyACM* STM32 NUCLEO ST-LINK VCP or /dev/ttyUSB*) on startup if available
            try
            {
                if (!TncPortConnected && TncPortComboBox.Items.Count > 0)
                {
                    bool autoConnected = false;
                    for (int idx = 0; idx < TncPortComboBox.Items.Count; idx++)
                    {
                        string portName = TncPortComboBox.Items[idx].ToString();
                        bool isCandidate = portName.IndexOf("ttyACM", StringComparison.OrdinalIgnoreCase) >= 0 ||
                                           portName.IndexOf("ttyUSB", StringComparison.OrdinalIgnoreCase) >= 0 ||
                                           portName.IndexOf("usbmodem", StringComparison.OrdinalIgnoreCase) >= 0 ||
                                           portName.IndexOf("usbserial", StringComparison.OrdinalIgnoreCase) >= 0;
                        if (isCandidate && portName.StartsWith("/dev/ttyACM", StringComparison.OrdinalIgnoreCase))
                        {
                            // Skip non-STMicroelectronics CDC-ACM ports (e.g. Pluto+ SDR 0456)
                            try
                            {
                                string devName = Path.GetFileName(portName);
                                string vidPath = $"/sys/class/tty/{devName}/device/../idVendor";
                                if (File.Exists(vidPath))
                                {
                                    string vid = File.ReadAllText(vidPath).Trim().ToLowerInvariant();
                                    if (vid != "0483") isCandidate = false;
                                }
                            }
                            catch { }
                        }
                        if (isCandidate)
                        {
                            TncPortComboBox.SelectedIndex = idx;
                            TncConnectButton_Click(this, EventArgs.Empty);
                            autoConnected = true;
                            break;
                        }
                    }
                    if (!autoConnected)
                    {
                        TncPortComboBox.SelectedIndex = 0; // Default to Pluto+ SDR (GNU Radio)
                    }
                }
            }
            catch { }
        }

        public void Transmit(object sender, EventArgs e)
        {
            Transmit_async();
        }


        public async Task Transmit_async()
        {
            string Sending_command = Command_HEX.Text != null ? Command_HEX.Text.Trim() : "";
            string Sending_coments = Comments.Text;

            if (isDummyRadioMode)
            {
                if (string.IsNullOrWhiteSpace(Sending_command))
                {
                    MessageBox.Show(isMorseRadioMode
                        ? "Please type text to transmit in Morse code."
                        : "Please type text or data to send in Dummy mode.",
                        isMorseRadioMode ? "Morse Text Empty" : "Dummy Data Empty",
                        MessageBoxButtons.OK, MessageBoxIcon.Warning);
                    return;
                }

                string morsePattern = isMorseRadioMode ? ConvertTextToMorse(Sending_command) : null;
                if (isMorseRadioMode)
                {
                    string textToPlay = Sending_command;
                    Task.Run(() =>
                    {
                        try
                        {
                            byte[] wav = BuildMorseWavBytes(textToPlay, 4);
                            if (wav != null && wav.Length > 44) PlayWavBytes(wav);
                        }
                        catch { }
                    });
                }

                string txPayload = isMorseRadioMode ? ("MORSE:" + Sending_command) : Sending_command;
                if (TncPortConnected || (plutoSdrConnected && plutoSdrLink != null && plutoSdrLink.IsConnected))
                {
                    TransmitButton.Enabled = false;
                    try
                    {
                        ChangeUplinkFrequency();
                        await Task.Delay(750);
                        TransmitDigipeaterMessage(txPayload);
                        await Task.Delay(750);
                        ChangeDownlinkFrequency();
                        if (RxDataTextBox != null)
                        {
                            RxDataTextBox.AppendText(isMorseRadioMode
                                ? $"[MORSE TX] \"{Sending_command}\" -> {morsePattern}\n"
                                : $"[DUMMY TX] {Sending_command}\n");
                        }
                    }
                    finally
                    {
                        TransmitButton.Enabled = true;
                    }
                }
                else
                {
                    if (RxDataTextBox != null)
                    {
                        RxDataTextBox.AppendText(isMorseRadioMode
                            ? $"[MORSE TX (Local)] \"{Sending_command}\" -> {morsePattern}\n"
                            : $"[DUMMY TX (Local)] {Sending_command}\n");
                    }
                }
                return;
            }

            if (string.IsNullOrWhiteSpace(Sending_command))
            {
                MessageBox.Show("Command is NULL or empty — rejected.", "Null Command Rejected", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }

            // Validate 13-byte hex format
            if (Sending_command.Length >= 38 && Regex.IsMatch(Sending_command.Substring(0, 38), @"^[0-9A-Fa-f]{2}( [0-9A-Fa-f]{2}){12}$"))
            {
                Console.WriteLine("13 bytes command");
                Sending_command = Sending_command.Substring(0, 38).ToUpper();
            }
            else
            {
                Console.WriteLine("invalid length or non-hex command");
                MessageBox.Show("Invalid or null 13-byte hex telecommand — rejected.", "Invalid Command Rejected", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }

            if (Sending_command == "00 00 00 00 00 00 00 00 00 00 00 00 00" ||
                Sending_command == "FF FF FF FF FF FF FF FF FF FF FF FF FF")
            {
                MessageBox.Show("The command is NULL (all 0x00 or all 0xFF) — rejected.\n", "Null Command Rejected", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }

            string[] cmdBytes = Sending_command.Split(' ');
            if (cmdBytes.Length != 13 || cmdBytes[0] != "53" || cmdBytes[1] == "00" ||
                (cmdBytes[2] == "00" && cmdBytes[3] == "00" && cmdBytes[4] == "00"))
            {
                MessageBox.Show(
                    "Telecommand rejected: header must be 0x53 with a non-null mission ID and opcode.\n",
                    "Invalid Telecommand Rejected",
                    MessageBoxButtons.OK,
                    MessageBoxIcon.Warning);
                return;
            }

            if ((cmdBytes[1] == "03" || cmdBytes[1] == "05" || cmdBytes[1] == "06" ||
                 cmdBytes[1] == "07" || cmdBytes[1] == "08" ||
                 ((cmdBytes[1] == "04" || cmdBytes[1] == "09" || cmdBytes[1] == "0A") &&
                  cmdBytes[2] != "1D" && cmdBytes[2] != "1E")) &&
                uint.TryParse(cmdBytes[9] + cmdBytes[10] + cmdBytes[11] + cmdBytes[12],
                              NumberStyles.HexNumber, CultureInfo.InvariantCulture, out uint txRsvSec) &&
                txRsvSec > 0u)
            {
                lastRsvTimeSec = txRsvSec;
                if (TncPortConnected)
                {
                    rsvScheduledActive = true;
                    rsvScheduledRunAt = DateTime.Now.AddSeconds(txRsvSec);
                    UpdateRsvRealTimeDisplay(ParseCommandHexBytes(), true, txRsvSec);
                    if (this.RxDataTextBox != null)
                    {
                        this.RxDataTextBox.AppendText($"[RSV TX] Scheduled after {FormatRunAfterDuration(txRsvSec)} (+{txRsvSec}s) -> actual run at {rsvScheduledRunAt:HH:mm:ss}\n");
                    }
                }
            }

            // Require explicit non-zero packet count on flash/partition download commands
            // (so downloads always strictly follow Start Address + No. of Packets instead of dumping ALL)
            bool isFlashDownloadCmd =
                cmdBytes[1] == "01" && cmdBytes[2] == "1D" &&
                ((cmdBytes[3] == "D1" && (cmdBytes[4] == "F2" || cmdBytes[4] == "F3" || cmdBytes[4] == "F4" || cmdBytes[4] == "F8")) ||
                 (cmdBytes[3] == "D2" && (cmdBytes[4] == "F1" || cmdBytes[4] == "F5" || cmdBytes[4] == "F6" || cmdBytes[4] == "F7" || cmdBytes[4] == "F8" || cmdBytes[4] == "FC")));
            if (isFlashDownloadCmd && cmdBytes[11] == "00" && cmdBytes[12] == "00")
            {
                MessageBox.Show(
                    "Packet count cannot be 0 for a download command.\nPlease set the Start Address and No. of Packets (e.g. 69 for Camera, 5 for ADCS/EPDM/HK).",
                    "Packet Count Required",
                    MessageBoxButtons.OK,
                    MessageBoxIcon.Warning);
                return;
            }

            if (!TncPortConnected)
            {
                Console.WriteLine("TX aborted: TNC / Pluto+ SDR is not connected.");
                MessageBox.Show(
                    "Not connected to Pluto+ SDR or TNC serial port.\nPlease click Connect first before transmitting.",
                    "Not Connected",
                    MessageBoxButtons.OK,
                    MessageBoxIcon.Warning);
                return;
            }

            TransmitButton.Enabled = false;
            try
            {
                //byte[] packet = Sending_command.ToString().Split(' ').Select(s => Convert.ToByte(s, 16)).ToArray();
                //byte[] packet_withB = new byte[packet.Length + 1];
                //packet_withB[0] = (byte)'B';     //'B' it is for Addnics receiver
                //Buffer.BlockCopy(packet, 0, packet_withB, 1, packet.Length);
                //byte[] KISSframe_toTNC = AX25packetToKISSframe(packet_withB);
                ////            byte[] KISSframe_toTNC = AX25packetToKISSframe(packet);

                //FmdRadioButton.Checked = true;
                await Task.Delay(100);

                ChangeUplinkFrequency();
                await Task.Delay(750);

                // Normalize HK1 / HK2 data_id (bytes 5..6 must be 00 F2 per gs_communicator.py / gs_app.c)
                string normHex = Sending_command.Trim().ToUpper();
                if (normHex.StartsWith("53 01 1D D1 F2 00 00 "))
                {
                    normHex = "53 01 1D D1 F2 00 F2 " + normHex.Substring(21);
                    Sending_command = normHex;
                    Command_HEX.Text = normHex;
                }
                else if (normHex.StartsWith("53 01 1D D2 F2 00 00 "))
                {
                    normHex = "53 01 1D D2 F2 00 F2 " + normHex.Substring(21);
                    Sending_command = normHex;
                    Command_HEX.Text = normHex;
                }
                else if (normHex.StartsWith("53 04 1D D3 F3 "))
                {
                    // Fetch Pair of Cam Images (53 04 1D D3 F3 <id> 00 00 00 00 00 00 00):
                    // <id> is in byte 5 (1-based: 01..FF), bytes 6..12 must be 00 so OBC never treats bytes 9..12 as reservation
                    string[] ft = normHex.Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
                    if (ft.Length == 13)
                    {
                        string idHex = ft[5];
                        if (idHex == "00")
                        {
                            idHex = (ft[12] != "00") ? ft[12] : "01";
                        }
                        normHex = $"53 04 1D D3 F3 {idHex} 00 00 00 00 00 00 00";
                        Sending_command = normHex;
                        Command_HEX.Text = normHex;
                    }
                }

                if (TncPortConnected)
                {
                    string cleanHex = Sending_command.Trim().ToUpper();
                    try
                    {
                        string[] txToks = cleanHex.Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
                        if (txToks.Length >= 13)
                        {
                            uint txStartAddr = ((uint)Convert.ToByte(txToks[7], 16) << 24) |
                                               ((uint)Convert.ToByte(txToks[8], 16) << 16) |
                                               ((uint)Convert.ToByte(txToks[9], 16) << 8) |
                                               Convert.ToByte(txToks[10], 16);
                            ushort txPkts = (ushort)((Convert.ToByte(txToks[11], 16) << 8) | Convert.ToByte(txToks[12], 16));
                            if (txStartAddr >= 0x04800000u && txStartAddr < 0x06800000u)
                            {
                                activeCamStartAddr = txStartAddr;
                            }
                            else if (cleanHex.StartsWith("53 01 1D D2 F6") || cleanHex.StartsWith("53 01 1D D4 F6"))
                            {
                                activeCamStartAddr = 0x05800000UL + (txStartAddr < 0x01000000u ? txStartAddr : 0u);
                            }
                            else if (cleanHex.StartsWith("53 01 1D D2 F5") || cleanHex.StartsWith("53 01 1D D4 F5") ||
                                     cleanHex.StartsWith("53 04 CC 5E BD"))
                            {
                                activeCamStartAddr = 0x04800000UL + (txStartAddr < 0x01000000u ? txStartAddr : 0u);
                            }
                            bool isFm2 = (txToks[3] == "D3" || txToks[3] == "D4");
                            string missionHint = "";
                            if (txToks[2] == "1D")
                            {
                                if (txToks[4] == "F8" || txToks[4] == "FC") missionHint = "ADCS";
                                else if (txToks[4] == "F7") missionHint = "EPDM";
                                else if (txToks[4] == "F5") missionHint = "CAM_RGB";
                                else if (txToks[4] == "F6") missionHint = "CAM_NIR";
                                else if (txToks[4] == "F1" && (txToks[3] == "D2" || txToks[3] == "D4")) missionHint = "CAM_LOG";
                                else if (txToks[4] == "F2" || txToks[4] == "F3") missionHint = "HK_1";
                                else if (txToks[4] == "FA") missionHint = "HK_2";
                                else if (txToks[4] == "F4") missionHint = "RSV_TABLE";
                                else if (txToks[4] == "F0") missionHint = "SEEK_PTR";
                                else if (txToks[4] == "F1") missionHint = "IMP_FLAGS";
                            }
                            sessionExcelLogger.NotifyDownloadCommand(txStartAddr, txPkts, isFm2, missionHint);
                        }
                    }
                    catch { }
                    if (plutoSdrConnected && plutoSdrLink != null && plutoSdrLink.IsConnected)
                    {
                        if (cleanHex.StartsWith("53 04 CC 5E BD") ||
                            cleanHex.StartsWith("53 04 1D D3 F3") ||
                            cleanHex.StartsWith("53 01 1D D2 F5") ||
                            cleanHex.StartsWith("53 01 1D D2 F6") ||
                            cleanHex.StartsWith("53 01 1D D4 F5") ||
                            cleanHex.StartsWith("53 01 1D D4 F6"))
                        {
                            camHistoryLines.Clear();
                            if (inputDialogCamera != null && !inputDialogCamera.IsDisposed)
                            {
                                inputDialogCamera.ResetForNewDownload();
                            }
                        }
                        string hexPayloadStr = cleanHex.StartsWith("HEX ") ? cleanHex.Substring(4).Trim() : cleanHex;
                        string[] hexTokens = hexPayloadStr.Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
                        byte[] payloadBytes = new byte[hexTokens.Length];
                        for (int hi = 0; hi < hexTokens.Length; hi++)
                        {
                            payloadBytes[hi] = Convert.ToByte(hexTokens[hi], 16);
                        }
                        plutoSdrLink.TransmitPayload(payloadBytes, cleanHex);
                        sessionExcelLogger.RecordLinkEvent("CMD_TX", cleanHex + (string.IsNullOrWhiteSpace(Sending_coments) ? "" : " | " + Sending_coments));
                        AppendUplinkToAddressDataExcel(cleanHex);
                        MarkExcelDirtyAndRefreshCounter();
                        if (cleanHex.StartsWith("53 01 1D D1 F5"))
                        {
                            RecordPingSent();
                        }
                    }
                    else if (plutoSdrConnected)
                    {
                        Console.WriteLine("TX error: Pluto+ SDR TCP link is disconnected.");
                        this.RxDataTextBox.AppendText("[ERROR] Pluto+ SDR TCP link disconnected — reconnect to GNU Radio.\n");
                    }
                    else
                    {
                        string uplinkCommand;

                        // Match gs_communicator.py & gs_app.c built-in command handlers
                        // DC    (53 04 CC 5E BE ...): Dummy Camera Capture ('MSN'+'CAM' -> ADCS -> Flash CAM partition, NO immediate downlink)
                        // CAMON (53 04 CC 5E BC ...): Real Camera Capture  ('MSN'+0xCA  -> ADCS -> Flash CAM partition, NO immediate downlink)
                        // CAM   (53 04 CC 5E BD ...): Unified Camera Data Downlink (streams stored Real or Dummy image from Flash CAM partition)
                        if (cleanHex == "53 04 CC 5E BE 00 D0 00 00 00 00 00 45")
                        {
                            uplinkCommand = "DC";
                        }
                        else if (cleanHex == "53 04 CC 5E BC 00 00 00 00 00 00 00 00")
                        {
                            uplinkCommand = "CAMON";
                        }
                        else if (cleanHex == "53 01 1D D1 F2 00 F2 00 00 00 00 00 01")
                        {
                            uplinkCommand = "HK1";
                        }
                        else if (cleanHex == "53 01 1D D1 F5 00 00 00 00 00 00 00 01" ||
                                 cleanHex == "53 01 1D D1 F5 00 00 00 00 00 00 00 00")
                        {
                            uplinkCommand = "PING";
                        }
                        else
                        {
                            if (cleanHex.StartsWith("53 04 CC 5E BD") ||
                                cleanHex.StartsWith("53 04 1D D3 F3") ||
                                cleanHex.StartsWith("53 01 1D D2 F5") ||
                                cleanHex.StartsWith("53 01 1D D2 F6"))
                            {
                                camHistoryLines.Clear();
                                if (inputDialogCamera != null && !inputDialogCamera.IsDisposed)
                                {
                                    inputDialogCamera.ResetForNewDownload();
                                }
                            }
                            uplinkCommand = cleanHex.StartsWith("HEX ") ? cleanHex : "HEX " + cleanHex;
                        }

                        TncPort.WriteLine(uplinkCommand);
                        sessionExcelLogger.RecordLinkEvent("CMD_TX", cleanHex + (string.IsNullOrWhiteSpace(Sending_coments) ? "" : " | " + Sending_coments));
                        AppendUplinkToAddressDataExcel(cleanHex);
                        MarkExcelDirtyAndRefreshCounter();
                        if (cleanHex.StartsWith("53 01 1D D1 F5"))
                        {
                            RecordPingSent();
                        }
                    }
                }

                await Task.Delay(750);
                ChangeDownlinkFrequency();
                DateTime dt = DateTime.Now;
                string time = dt.ToString("yyyy/MM/dd HH:mm:ss");

                //            RxDataTextBox.Text += "#(" + time + ")" + " CMD: " + Sending_command + "\n";
                this.RxDataTextBox.AppendText("#(" + time + ")" + " CMD: " + Sending_command + "\n\n\n\n");

                await Task.Delay(500);
            }
            catch (Exception ex)
            {
                Console.WriteLine("TX error: " + ex.Message);
                try { this.RxDataTextBox.AppendText("[TX ERROR] " + ex.Message + "\n"); } catch { }
            }
            finally
            {
                if (TncPortConnected)
                {
                    TransmitButton.Enabled = true;
                }
            }
        }

        public void TransmitDummyCameraCommand()
        {
            Command_HEX.Text = "53 04 CC 5E BE 00 D0 00 00 00 00 00 45";
            Comments.Text = "Dummy Camera Capture to Flash (MSN+CAM -> ADCS / DC)";
            var _ = Transmit_async();
        }

        public void TransmitRealCameraCommand(int targetImageIndex = 0)
        {
            uint partBase = 0x04800000u;
            byte op3 = 0xF5; // CAM RGB default

            if (cmbAddrPreset != null && cmbAddrPreset.SelectedIndex > 0 &&
                cmbAddrPreset.SelectedIndex < AddressPresets.Length &&
                AddressPresets[cmbAddrPreset.SelectedIndex].Item2 == 0x05600000u)
            {
                partBase = 0x05600000u;
                op3 = 0xF6; // CAM NIR
            }

            uint addr = partBase;
            if (txtStartAddr != null && TryParseHexAddress(txtStartAddr.Text, out uint enteredAddr))
            {
                if (enteredAddr >= 0x05600000u && enteredAddr < 0x06400000u)
                {
                    partBase = 0x05600000u;
                    addr = enteredAddr;
                    op3 = 0xF6; // CAM NIR
                }
                else if (enteredAddr >= 0x04800000u && enteredAddr < 0x05600000u)
                {
                    partBase = 0x04800000u;
                    addr = enteredAddr;
                    op3 = 0xF5; // CAM RGB
                }
                else if (enteredAddr > 0u && enteredAddr < 0x01000000u)
                {
                    // Relative byte offset entered (e.g. via Skip when HK_1 was selected)
                    addr = partBase + enteredAddr;
                }
            }

            uint skipVal = ReadCurrentSkipPackets();
            if (targetImageIndex > 0)
            {
                addr = partBase;
            }
            else if (addr == partBase && skipVal > 0u)
            {
                addr = ComputeStartAddressFromSkip(partBase, skipVal);
            }

            ushort pkts = (targetImageIndex > 0) ? (ushort)200 : (ushort)69;
            if (numPacketCount != null && numPacketCount.Value > 0)
            {
                pkts = (ushort)Math.Min(65535, (int)numPacketCount.Value);
            }

            byte dataIdHi = (targetImageIndex > 0 && targetImageIndex <= 255) ? (byte)0xCA : (byte)0x00;
            byte dataIdLo = (targetImageIndex > 0 && targetImageIndex <= 255) ? (byte)targetImageIndex : (byte)0x00;

            Command_HEX.Text = string.Format(
                "53 01 1D D2 {0:X2} {1:X2} {2:X2} {3:X2} {4:X2} {5:X2} {6:X2} {7:X2} {8:X2}",
                op3, dataIdHi, dataIdLo,
                (addr >> 24) & 0xFF, (addr >> 16) & 0xFF, (addr >> 8) & 0xFF, addr & 0xFF,
                (pkts >> 8) & 0xFF, pkts & 0xFF);
            Comments.Text = (targetImageIndex > 0)
                ? string.Format("Download CAM {0} Image #{1} (@ 0x{2:X8}, max {3} Pkts)",
                    op3 == 0xF6 ? "NIR" : "RGB", targetImageIndex, addr, pkts)
                : string.Format("Download CAM {0} MSN (@ 0x{1:X8} - Skip {2}, {3} Pkts)",
                    op3 == 0xF6 ? "NIR" : "RGB", addr, (addr >= partBase ? (addr - partBase) / PacketByteStride : 0u), pkts);
            var _ = Transmit_async();
        }

        public void TransmitRealCameraCaptureCommand()
        {
            Command_HEX.Text = "53 04 CC 5E BC 00 00 00 00 00 00 00 00";
            Comments.Text = "Real Camera Capture to Flash (MSN+0xCA -> ADCS / CAMON)";
            var _ = Transmit_async();
        }

        public void TransmitFetchCamPairCommand(int pairId)
        {
            int idx = Math.Max(1, Math.Min(255, pairId));
            Command_HEX.Text = string.Format("53 04 1D D3 F3 {0:X2} 00 00 00 00 00 00 00", idx);
            Comments.Text = string.Format("Fetch Pair of Cam Images from Camera (CC {0:X2} 00)", idx);
            var _ = Transmit_async();
        }

        public void TransmitFetchCamLogsCommand()
        {
            Command_HEX.Text = "53 04 1D D3 F2 00 00 00 00 00 00 00 00";
            Comments.Text = "Fetch Camera Logs from Camera Payload (0xCB)";
            var _ = Transmit_async();
        }

        public void TransmitHkCommand(int pktCount)
        {
            if (pktCount <= 0) pktCount = 1;
            Command_HEX.Text = string.Format("53 01 1D D1 F2 00 F2 00 00 00 00 {0:X2} {1:X2}", (pktCount >> 8) & 0xFF, pktCount & 0xFF);
            Comments.Text = pktCount == 1
                ? "Request Live HK Telemetry (HK1 - 1 Pkt)"
                : string.Format("Download Stored HK Data ({0} Pkts @ 128B)", pktCount);
            var _ = Transmit_async();
        }

        private byte[] AX25packetToKISSframe(byte[] ax25packet)
        {
            byte[] KISSframe_temp = new byte[3 + 2 * ax25packet.Length];
            int index2 = 0; //index for ax25packet_encoded 

            if (TncBaudComboBox.Text == "115200")
            {
                System.Diagnostics.Trace.WriteLine("ADDNICS TNC");
                //                KISSframe_temp[index2++] = 0x42;  //ADDNICS 600bps header
            }

            KISSframe_temp[index2++] = 0xC0;  //KISS header (index2 = 0)
            KISSframe_temp[index2++] = 0x00;    //port number (index2 = 1)

            for (int index1 = 0; index1 < ax25packet.Length; index1++)
            {
                if (ax25packet[index1] == 0xC0)   //0xC0
                {
                    //Replace with 0xDB 0xDC
                    KISSframe_temp[index2++] = 0xDB;
                    KISSframe_temp[index2++] = 0xDC;
                }
                else if (ax25packet[index1] == 0xDB)   //0xDB
                {
                    //Replace with 0xDB 0xDD
                    KISSframe_temp[index2++] = 0xDB;
                    KISSframe_temp[index2++] = 0xDD;
                }
                else KISSframe_temp[index2++] = ax25packet[index1];

            }

            KISSframe_temp[index2++] = 0xC0;    //KISS footer

            byte[] KISSframe = new byte[index2];
            Buffer.BlockCopy(KISSframe_temp, 0, KISSframe, 0, index2);

            for (int i = 0; i < KISSframe.Length; i++)
            {
                System.Diagnostics.Trace.Write(string.Format("{0,3:X2}", KISSframe[i]));
            }
            System.Diagnostics.Trace.WriteLine("");

            return KISSframe;
        }

        public void ChangeFrequency(int freq)
        {
            //Set radio for command uplink
            if (RadioPortConnected == true)
            {
                //            byte[] frequency_command = { 0xFE, 0xFE, 0x00, 0x9D, 0x00, 0x00, 0x30, 0x31, 0x35, 0x04, 0xFD };   //435.313MHz
                byte[] freqCMD = new byte[11];
                freqCMD[0] = 0xFE;
                freqCMD[1] = 0xFE;
                freqCMD[2] = 0x00;
                freqCMD[3] = BitConverter.GetBytes(civAddress)[0];
                freqCMD[4] = 0x00; //Change freqency command 0x00
                freqCMD[5] = BitConverter.GetBytes(freq / 1 % 10 + freq / 10 % 10 * 16)[0];    //0x12 -> XXXXXXXX12Hz
                freqCMD[6] = BitConverter.GetBytes(freq / 100 % 10 + freq / 1000 % 10 * 16)[0];    //0x34 -> XXXXXX34XXHz
                freqCMD[7] = BitConverter.GetBytes(freq / 10000 % 10 + freq / 100000 % 10 * 16)[0];    //0x56 -> XXXX56XXXXHz
                freqCMD[8] = BitConverter.GetBytes(freq / 1000000 % 10 + freq / 10000000 % 10 * 16)[0];    //0x78 -> XX78XXXXXXHz
                freqCMD[9] = BitConverter.GetBytes(freq / 100000000 % 10 + freq / 1000000000 % 10 * 16)[0];    //0x90 -> 90XXXXXXXXHz
                freqCMD[10] = 0xFD;

                //Console.WriteLine(BitConverter.ToString(freqCMD));
                RadioPort.Write(freqCMD, 0, freqCMD.Length);
            }


        }


        public delegate void UpdateTrackingValueDelegate(int frequency, double azimuth, double elevation);

        public void UpdateTrakingValue(int frequency, double azimuth, double elevation)
        {
            freqLabel.Text = (frequency / 1000000.0).ToString("000.000000");
            elevationLabel.Text = elevation.ToString("00.0");
            azimuthLabel.Text = azimuth.ToString("000.0");

            ChangeFrequency(frequency);


            if (elevation > -10)
            {
                if (rotatorModelComboBox.SelectedIndex == 0)
                {
                    prosistelRotatorCommand(azimuth, elevation);
                }
                else
                {
                    yaesuRotatorCommand(azimuth, elevation);
                }
            }
            else
            {
                if (rotatorModelComboBox.SelectedIndex == 0)
                {
                    prosistelRotatorCommand(azHomeValue, elHomeValue);
                }
                else
                {
                    yaesuRotatorCommand(azHomeValue, elHomeValue);
                }
            }

        }

        //tracking function that timer call every 1 or 0.1 sec
        public void satTracking(object sender, EventArgs e)
        {
            if (this.IsDisposed || !this.IsHandleCreated)
            {
                return;
            }

            try
            {
                double deltaT = 0.1;         //deltaT = 0.1s
                double speedOfLight = 299792458;      //unit : m/s
                int correctedFreqency;
                double rangingSpeed;

                UpdateTrackingValueDelegate UTVD = new UpdateTrackingValueDelegate(UpdateTrakingValue);

                if (selectedTle == null)
                {
                    this.Invoke(UTVD, 0, azHomeValue, elHomeValue);
                    return;
                }

                if (!trackingCheckBox.Checked)
                {
                    if (uplinkFlag)
                    {
                        //FM uplink
                        correctedFreqency = (int)((ulFreq + freqAddjustValue));
                    }
                    else
                    {
                        if (CwRadioButton.Checked)
                        {
                            //CW listning
                            correctedFreqency = (int)((cwFreq + freqAddjustValue));
                        }
                        else
                        {
                            //FM downlink
                            correctedFreqency = (int)((dlFreq + freqAddjustValue));
                        }
                    }
                    if (plutoSdrConnected && plutoSdrLink != null && plutoSdrLink.IsConnected)
                    {
                        plutoSdrLink.SetDopplerOffsets(-freqAddjustValue, freqAddjustValue);
                    }
                    this.Invoke(UTVD, correctedFreqency, azHomeValue, elHomeValue);
                    return;
                }

                //Create Time points
                EpochTime currentTime = new EpochTime(DateTime.UtcNow);
                EpochTime nextTime = new EpochTime(DateTime.UtcNow.AddMilliseconds(deltaT * 1000));
                //Calculate Satellite Position and Speed
                One_Sgp4.Sgp4 sgp4Propagator = new Sgp4(selectedTle, Sgp4.wgsConstant.WGS_84);
                //set calculation parameters StartTime, EndTime and caclulation steps in minutes
                sgp4Propagator.runSgp4Cal(currentTime, nextTime, 1 / 60.0 * deltaT);  //100msec
                List<One_Sgp4.Sgp4Data> resultDataList = sgp4Propagator.getResults();
                if (resultDataList == null || resultDataList.Count < 2)
                {
                    return;
                }

                One_Sgp4.Coordinate observer = new Coordinate(latitude, longitude, height);

                //Calculate Sperical Coordinates from an Observer to Satellite
                //returns 3D-Point with range(km), azimuth(radians), elevation(radians) to the Satellite
                One_Sgp4.Point3d spherical = One_Sgp4.SatFunctions.calcSphericalCoordinate(observer, currentTime, resultDataList[0]);
                One_Sgp4.Point3d nextSpherical = One_Sgp4.SatFunctions.calcSphericalCoordinate(observer, currentTime, resultDataList[1]);

                rangingSpeed = (nextSpherical.x - spherical.x) * 1000 / deltaT;  //unit : m/s

                if (uplinkFlag)
                {
                    //FM uplink
                    correctedFreqency = (int)((ulFreq - freqAddjustValue) * (1 + rangingSpeed / speedOfLight));
                }
                else
                {
                    if (CwRadioButton.Checked)
                    {
                        //CW listning
                        correctedFreqency = (int)((cwFreq + freqAddjustValue) * (1 - rangingSpeed / speedOfLight));
                    }
                    else
                    {
                        //FM downlink
                        correctedFreqency = (int)((dlFreq + freqAddjustValue) * (1 - rangingSpeed / speedOfLight));
                    }
                }

                if (plutoSdrConnected && plutoSdrLink != null && plutoSdrLink.IsConnected)
                {
                    double rxDopplerHz = (dlFreq + freqAddjustValue) * (-rangingSpeed / speedOfLight) + freqAddjustValue;
                    double txDopplerHz = ulFreq * (rangingSpeed / speedOfLight) - freqAddjustValue;
                    plutoSdrLink.SetDopplerOffsets(txDopplerHz, rxDopplerHz);
                }

                this.Invoke(UTVD, correctedFreqency, spherical.y, spherical.z);
            }
            catch { }
        }

        public void ChangeUplinkFrequency()
        {
            uplinkFlag = true;
        }

        public void ChangeDownlinkFrequency()
        {
            uplinkFlag = false;
        }

        public void ChangeCW()
        {
            //Set radio for command uplink
            if (RadioPortConnected == true)
            {
                byte[] radioMode_CW = { 0xFE, 0xFE, 0x00, 0x7C, 0x01, 0x03, 0x01, 0xFD, 0xFE, 0xFE, 0x00, 0x7C, 0x1A, 0x06, 0x00, 0x00, 0xFD };   //CW, Data mode off
                radioMode_CW[3] = BitConverter.GetBytes(civAddress)[0];
                RadioPort.Write(radioMode_CW, 0, radioMode_CW.Length);
            }
        }

        public void ChangeFMD()
        {
            //Set radio for command uplink
            if (RadioPortConnected == true)
            {
                byte[] radioMode_FMD = { 0xFE, 0xFE, 0x00, 0x7C, 0x01, 0x05, 0x01, 0xFD, 0xFE, 0xFE, 0x00, 0x7C, 0x1A, 0x06, 0x01, 0x01, 0xFD };  //FM, Data mode on
                radioMode_FMD[3] = BitConverter.GetBytes(civAddress)[0];
                RadioPort.Write(radioMode_FMD, 0, radioMode_FMD.Length);
            }
        }

        private void TncConnectButton_Click(object sender, EventArgs e)
        {
            try
            {
                if (!TncPortConnected)
                {
                    if (TncPortComboBox.Text == PlutoSdrLink.DisplayPortName)
                    {
                        plutoSdrLink = new PlutoSdrLink("127.0.0.1", 8001, 8002);
                        sessionExcelLogger.SetPlutoDirectMode(true);
                        plutoSdrLink.OnAx25FrameDecoded += (frameRec) =>
                        {
                            try
                            {
                                sessionExcelLogger.RecordPlutoAx25Frame(frameRec);
                                if (frameRec != null && frameRec.Category == "ACK")
                                {
                                    RecordAckReceived();
                                }
                                else if (frameRec != null && frameRec.Category == "NACK")
                                {
                                    RecordNackReceived();
                                }
                                else
                                {
                                    EnqueueGmskPacketSound();
                                }
                                MarkExcelDirtyAndRefreshCounter();
                            }
                            catch { }
                        };
                        plutoSdrLink.OnTextReceived += (msg) =>
                        {
                            try
                            {
                                ProcessSerialBytes(Encoding.ASCII.GetBytes(msg));
                            }
                            catch { }
                        };
                        plutoSdrLink.Connect();
                        plutoSdrConnected = true;
                        TncPortConnected = true;
                        TransmitButton.Enabled = true;
                        TncPortComboBox.Enabled = false;
                        TncBaudComboBox.Enabled = false;
                        TncConnectButton.Text = "DisConnect";

                        FmdRadioButton.Checked = true;
                        FmdRadioButton.Enabled = true; // Telemetry
                        CwRadioButton.Enabled = true;  // Digipeater
                        return;
                    }

                    sessionExcelLogger.SetPlutoDirectMode(false);

                    int baud = 115200;
                    string baudStr = TncBaudComboBox.SelectedItem != null ? TncBaudComboBox.SelectedItem.ToString() : TncBaudComboBox.Text;
                    if (!int.TryParse(baudStr, out baud) || baud <= 0)
                    {
                        baud = 115200;
                    }
                    TncBaudComboBox.Text = baud.ToString();

                    TncPort.PortName = TncPortComboBox.Text;
                    TncPort.BaudRate = baud;
                    TncPort.DataBits = 8;
                    TncPort.Parity = Parity.None;
                    TncPort.StopBits = StopBits.One;
                    TncPort.NewLine = "\r\n";
                    if (baud != 115200)
                    {
                        TncPort.DtrEnable = true;
                        TncPort.Handshake = Handshake.RequestToSend;
                    }
                    else
                    {
                        // Assert DTR for USB CDC-ACM / STM32 NUCLEO ST-LINK VCP (no flow control)
                        TncPort.DtrEnable = true;
                        TncPort.RtsEnable = false;
                        TncPort.Handshake = Handshake.None;
                        System.Diagnostics.Trace.WriteLine("Connect STM32WL55 / ADDNICS TNC @ 115200");
                    }
                    TncPort.Open();
                    try { TncPort.DiscardInBuffer(); } catch { }
                    TELEMETRY_FLAG = true;
                    DIGIPEATER_FLAG = false;
                    TncPortConnected = false; // prevent FmdRadioButton_CheckedChanged from auto-TXing on connect
                    FmdRadioButton.Checked = true;
                    FmdRadioButton.Enabled = true; // Telemetry
                    CwRadioButton.Enabled = true;  // Digipeater
                    TncPortConnected = true;
                    TransmitButton.Enabled = true;
                    TncPortComboBox.Enabled = false;
                    TncBaudComboBox.Enabled = false;
                    TncConnectButton.Text = "DisConnect";

                    if (baud == 115200)
                    {
                        try
                        {
                            TncPort.Write("\r\n");
                            System.Threading.Thread.Sleep(40);
                            TncPort.Write("PA HP\r\n");
                            System.Threading.Thread.Sleep(40);
                            TncPort.Write("PWR 22\r\n");
                            System.Threading.Thread.Sleep(40);
                            TncPort.Write("STATUS\r\n");
                        }
                        catch { }
                    }
                }
                else
                {
                    if (plutoSdrConnected)
                    {
                        if (plutoSdrLink != null)
                        {
                            plutoSdrLink.Disconnect();
                            plutoSdrLink = null;
                        }
                        plutoSdrConnected = false;
                    }
                    else
                    {
                        TncPort.Close();
                    }
                    TncPortConnected = false;
                    TransmitButton.Enabled = false;
                    TncPortComboBox.Enabled = true;
                    TncBaudComboBox.Enabled = true;
                    TncConnectButton.Text = "Connect";

                    FmdRadioButton.Enabled = false; // Telemetry
                    CwRadioButton.Enabled = false;  //Digipeater

                }
            }
            catch (Exception ex)
            {
                string hint = ex.Message.IndexOf("Permission", StringComparison.OrdinalIgnoreCase) >= 0
                    ? "\n\nLinux fix: run 'sudo usermod -aG dialout $USER' and re-login (or 'sudo chmod 666 " + TncPortComboBox.Text + "')."
                    : "";
                DialogResult result = MessageBox.Show(
                              $"Problem in connection to {TncPortComboBox.Text}\n{ex.Message}{hint}",
                              "Port not found!");
            }
        }

        private void RadioConnectButton_Click(object sender, EventArgs e)
        {

            try
            {
                if (!RadioPortConnected)
                {
                    RadioPort.PortName = RadioPortComboBox.Text;
                    RadioPort.BaudRate = Convert.ToInt32(RadioBaudComboBox.SelectedItem);
                    RadioPort.DataBits = 8;
                    RadioPort.Parity = Parity.None;
                    RadioPort.StopBits = StopBits.One;
                    RadioPort.RtsEnable = true;
                    RadioPort.Open();
                    RadioPortConnected = true;
                    RadioPortComboBox.Enabled = false;
                    //CwRadioButton.Enabled = true;
                    //FmdRadioButton.Enabled = true;
                    //CwRadioButton.Checked = true;
                    RadioBaudComboBox.Enabled = false;
                    //ChangeCW();
                    RadioConnectButton.Text = "DisConnect";
                }
                else
                {
                    RadioPort.Close();
                    RadioPortConnected = false;
                    RadioPortComboBox.Enabled = true;
                    //CwRadioButton.Enabled = false;
                    //FmdRadioButton.Enabled = false;
                    RadioBaudComboBox.Enabled = true;
                    RadioConnectButton.Text = "Connect";
                }
            }
            catch (Exception ex)
            {
                DialogResult result = MessageBox.Show(
                              $"Problem in connection to {RadioPortComboBox.Text}\n{ex.Message}",
                              "Port not found!");
            }

        }

        private void MainForm_FormClosing(object sender, FormClosingEventArgs e)
        {
            try
            {
                if (autoSaveExcelTimer != null) autoSaveExcelTimer.Stop();
                if (chkAutoSaveExcel != null && chkAutoSaveExcel.Checked && sessionExcelLogger.HasAnyData() && autoSaveDirty)
                {
                    string folder = GetOrCreateAutoSaveSessionFolder();
                    sessionExcelLogger.ExportAllToFolder(folder, RxDataTextBox != null ? RxDataTextBox.Text : null);
                }
            }
            catch { }
            try { plutoSdrLink?.Disconnect(); } catch { }
            try { if (TncPort.IsOpen) TncPort.Close(); } catch { }
            try { if (RadioPort.IsOpen) RadioPort.Close(); } catch { }
            try { if (RotatorPort.IsOpen) RotatorPort.Close(); } catch { }
            try { trackingTimer?.Stop(); } catch { }
            try { serialPollTimer?.Stop(); } catch { }
        }

        private void SetCommandInputDummyMode(bool dummy, bool morse = false)
        {
            isDummyRadioMode = dummy;
            isMorseRadioMode = dummy && morse;
            if (CommandLabel != null)
            {
                CommandLabel.Text = !dummy ? "Command(HEX)" : (morse ? "Morse Text" : "Dummy Data");
            }
            if (Command_HEX != null)
            {
                if (dummy)
                {
                    Command_HEX.Mask = "";
                    Command_HEX.MaxLength = 128;
                    Command_HEX.Multiline = true;
                    int dummyW = (tabPage1 != null) ? Math.Max(520, tabPage1.ClientSize.Width - Command_HEX.Left - 18) : 560;
                    Command_HEX.Size = new Size(dummyW, 48);
                    Command_HEX.Text = "";
                }
                else
                {
                    Command_HEX.Multiline = false;
                    Command_HEX.Size = new Size(390, 24);
                    Command_HEX.Mask = ">AA AA AA AA AA AA AA AA AA AA AA AA AA";
                    Command_HEX.Text = "00000000000000000000000000";
                }
            }
            Control[] cmdParamCtrls = new Control[]
            {
                cmbQuickCommand, cmbAddrPreset, lblSkipPkts, numSkipPackets,
                lblStartAddr, txtStartAddr, lblPktCount, numPacketCount,
                lblPktHexPreview, btnApplyCmdParams
            };
            foreach (Control c in cmdParamCtrls)
            {
                if (c != null)
                {
                    c.Enabled = !dummy;
                    c.Visible = !dummy;
                }
            }
        }

        private void CwRadioButton_CheckedChanged(object sender, EventArgs e)
        {
            if (CwRadioButton != null && CwRadioButton.Checked)
            {
                SetCommandInputDummyMode(false);
                if (digipeaterWindow == null || digipeaterWindow.IsDisposed)
                {
                    digipeaterWindow = new sendDialogDigipeaterCMD(this);
                    digipeaterWindow.Show();
                }
                else
                {
                    digipeaterWindow.BringToFront();
                }

                TELEMETRY_FLAG = false;
                DIGIPEATER_FLAG = true;
                TransmitButton.Enabled = false;

                if (TncPortConnected || (plutoSdrConnected && plutoSdrLink != null && plutoSdrLink.IsConnected))
                {
                    CommandString = "53 02 DF AB D1 00 00 00 00 00 00 00 00";
                    Transmit(sender, e);
                }
            }
            else if (CwRadioButton != null && !CwRadioButton.Checked)
            {
                if (TncPortConnected || plutoSdrConnected)
                {
                    TransmitButton.Enabled = true;
                }
            }
        }

        private void FmdRadioButton_CheckedChanged(object sender, EventArgs e)
        {
            if (FmdRadioButton != null && FmdRadioButton.Checked)
            {
                SetCommandInputDummyMode(false);
                if (digipeaterWindow != null && !digipeaterWindow.IsDisposed)
                {
                    digipeaterWindow.Close();
                }

                if (TncPortConnected || plutoSdrConnected)
                {
                    TransmitButton.Enabled = true;
                }

                if (TncPort != null && TncPort.IsOpen && TncPort.BaudRate != 115200)
                {
                    ReceiveData("MODETELE");
                }
                if (TncPortConnected || (plutoSdrConnected && plutoSdrLink != null && plutoSdrLink.IsConnected))
                {
                    CommandString = "53 02 FD BA D0 00 00 00 00 00 00 00 00";
                    Transmit(sender, e);
                }
                TELEMETRY_FLAG = true;
                DIGIPEATER_FLAG = false;
            }
        }

        public void TransmitDigipeaterMessage(string message)
        {
            if (string.IsNullOrEmpty(message)) return;
            byte[] msgBytes = Encoding.UTF8.GetBytes(message);
            if (msgBytes.Length > 128)
            {
                Array.Resize(ref msgBytes, 128);
            }

            if (plutoSdrConnected && plutoSdrLink != null && plutoSdrLink.IsConnected)
            {
                plutoSdrLink.TransmitPayload(msgBytes, "DPM: " + message);
                sessionExcelLogger.RecordLinkEvent("DPM_TX", message);
            }
            else if (TncPort != null && TncPort.IsOpen)
            {
                TncPort.WriteLine("DPM " + message);
                sessionExcelLogger.RecordLinkEvent("DPM_TX", message);
            }
        }

        public void ReceiveData(string data)
        {
            if (TncPort.IsOpen)
            {
                var temp_data = data + " 7e ";

                //var temp_data = data;

                if (temp_data.Length != 51)
                {
                    temp_data = temp_data.PadRight(51, '0');
                }

                TncPort.WriteLine(temp_data);

            }
        }

        private void SerialPollTimer_Tick(object sender, EventArgs e)
        {
            if (plutoSdrConnected || !TncPortConnected || TncPort == null || !TncPort.IsOpen || isPollingSerial)
            {
                return;
            }
            byte[] actual = null;
            try
            {
                isPollingSerial = true;
                lock (serialReadLock)
                {
                    if (!TncPort.IsOpen) return;
                    int avail = TncPort.BytesToRead;
                    if (avail <= 0) return;
                    byte[] buf = new byte[avail];
                    int n = TncPort.Read(buf, 0, avail);
                    if (n > 0)
                    {
                        if (n == avail) actual = buf;
                        else
                        {
                            actual = new byte[n];
                            Buffer.BlockCopy(buf, 0, actual, 0, n);
                        }
                    }
                }
                if (actual != null)
                {
                    ProcessSerialBytes(actual);
                }
            }
            catch { }
            finally
            {
                isPollingSerial = false;
            }
        }

        private void ProcessSerialBytes(byte[] SerialGetData)
        {
            if (SerialGetData == null || SerialGetData.Length == 0) return;

            if (TELEMETRY_FLAG == true && DIGIPEATER_FLAG == false)
            {
                AddRxDataDelegate add = new AddRxDataDelegate(AddRxData);
                updateSaveReceiveButton();

                // STM32WL55 GS (115200 baud) and Pluto+ SDR emit UTF-8 text/JSON lines;
                // only treat as binary KISS when NOT in 115200 text console mode.
                bool isTextConsoleMode = plutoSdrConnected || (TncPort != null && TncPort.BaudRate == 115200);
                bool hasKissOrBinary = false;
                if (!isTextConsoleMode)
                {
                    for (int i = 0; i < SerialGetData.Length; i++)
                    {
                        byte b = SerialGetData[i];
                        if (b == 0xC0 || (b < 0x09) || (b > 0x0D && b < 0x20) || b > 0x7E)
                        {
                            hasKissOrBinary = true;
                            break;
                        }
                    }
                }

                string displayStr;
                if (!hasKissOrBinary)
                {
                    displayStr = Encoding.UTF8.GetString(SerialGetData).Replace("\0", "").Replace("\r\n", "\n").Replace("\r", "\n");
                    if (displayStr.Length == 0) return;
                }
                else
                {
                    StringBuilder sb = new StringBuilder();
                    for (int i = 0; i < SerialGetData.Length; i++)
                    {
                        byte EachData = SerialGetData[i];
                        sb.AppendFormat("{0:X2} ", EachData);
                        if (EachData == 0xC0)
                        {
                            if (ReceivedDataKissFrameFlag)
                            {
                                ReceivedDataKissFrameFlag = false;
                                sb.Append("\n");
                            }
                            else
                            {
                                ReceivedDataKissFrameFlag = true;
                            }
                        }
                    }
                    sb.Append("\n\n");
                    displayStr = sb.ToString();
                }

                if (this.RxDataTextBox.InvokeRequired)
                {
                    this.RxDataTextBox.BeginInvoke(add, displayStr);
                }
                else
                {
                    AddRxData(displayStr);
                }

                try
                {
                    string rawText = Encoding.UTF8.GetString(SerialGetData).Replace("\0", "");
                    if (rawText.Length == 0) return;
                    if (this.InvokeRequired)
                    {
                        this.BeginInvoke((MethodInvoker)delegate {
                            FeedCwSerialChunk(rawText);
                        });
                    }
                    else
                    {
                        FeedCwSerialChunk(rawText);
                    }
                }
                catch { }
            }
        }

        //Downlink Terminal Setting
        private void DataReceived(object Sender, SerialDataReceivedEventArgs e)
        {
            if (TELEMETRY_FLAG == true && DIGIPEATER_FLAG == false)
            {
                try
                {
                    byte[] actual = null;
                    lock (serialReadLock)
                    {
                        if (!TncPort.IsOpen) return;
                        int avail = TncPort.BytesToRead;
                        if (avail > 0)
                        {
                            byte[] SerialGetData = new byte[avail];
                            int n = TncPort.Read(SerialGetData, 0, avail);
                            if (n > 0)
                            {
                                if (n == avail) actual = SerialGetData;
                                else
                                {
                                    actual = new byte[n];
                                    Buffer.BlockCopy(SerialGetData, 0, actual, 0, n);
                                }
                            }
                        }
                    }
                    if (actual != null)
                    {
                        ProcessSerialBytes(actual);
                    }
                }
                catch { }
            }
            else if (TELEMETRY_FLAG == false && DIGIPEATER_FLAG == true)
            {
                AddRxDataDelegate add_dp = new AddRxDataDelegate(AddRxDPData);
                byte[] SerialGetData_DP = new byte[TncPort.BytesToRead];
                string ReceivedDataString_DP = string.Empty;

                try
                {
                    TncPort.Read(SerialGetData_DP, 0, SerialGetData_DP.Length);

                    for (int i = 0; i < SerialGetData_DP.Length; i++)
                    {
                        byte EachData = SerialGetData_DP[i];
                        ReceivedDataString_DP += string.Format("{0:X2} ", EachData);

                    }

                }

                catch
                {
                    //Protect error
                }

                finally
                {

                    DateTime dt = DateTime.Now;
                    string time = dt.ToString("yyyy/MM/dd HH:mm:ss");

                    // Remove spaces to ensure the string has only hex characters
                    ReceivedDataString_DP = ReceivedDataString_DP.Replace(" ", "");
                    string asciiString = "";

                    // Loop through each pair of characters (each byte) in the string
                    for (int i = 0; i < ReceivedDataString_DP.Length; i += 2)
                    {
                        // Extract the byte (2 characters at a time) and convert to byte
                        byte currentByte = Convert.ToByte(ReceivedDataString_DP.Substring(i, 2), 16);

                        // Convert the byte to its ASCII character if it's printable
                        if (currentByte >= 32 && currentByte <= 126) // ASCII printable range
                        {
                            char asciiChar = Convert.ToChar(currentByte);
                            asciiString += asciiChar; // Append the character to the string
                            Console.WriteLine($"Original byte: 0x{currentByte:X2}, ASCII: {asciiChar}");
                        }
                        else
                        {
                            Console.WriteLine($"Original byte: 0x{currentByte:X2}, Non-printable");
                        }
                    }

                    digipeaterWindow.RichTextBox_DigipeaterForm.Invoke(add_dp, asciiString);
                    asciiString = string.Empty;
                    SerialGetData_DP = new byte[0];
                    digipeaterWindow.RichTextBox_DigipeaterForm.Invoke(add_dp, "\n\n");
                }
            }
        }

        private void AddRxDPData(string data)
        {
            digipeaterWindow.RichTextBox_DigipeaterForm.Focus();
            digipeaterWindow.RichTextBox_DigipeaterForm.AppendText(data);
        }

        private void updateSaveReceiveButton()
        {
            // Check if invocation is required
            if (SaveReceiveDataButton.InvokeRequired)
            {
                // Use Invoke to marshal the call to the UI thread
                SaveReceiveDataButton.Invoke(new MethodInvoker(updateSaveReceiveButton));
            }
            else
            {
                // Safe to update the control directly
                SaveReceiveDataButton.Enabled = true; // Example action
            }
        }

        private string GetSafeSavingRootPath()
        {
            try
            {
                string cfg = null;
                try { cfg = Properties.Settings.Default.savingPath; } catch { }
                if (!string.IsNullOrWhiteSpace(cfg) && !cfg.StartsWith(".."))
                {
                    string p = cfg.Replace('\\', Path.DirectorySeparatorChar);
                    if (!Directory.Exists(p)) Directory.CreateDirectory(p);
                    return p;
                }
            }
            catch { }
            return ResolveStorageDir("LOG_DETAILS");
        }

        private static readonly object _addressExcelLock = new object();

        private void AppendUplinkToAddressDataExcel(string cleanHex)
        {
            if (string.IsNullOrWhiteSpace(cleanHex)) return;
            string hexCmd = cleanHex.StartsWith("HEX ") ? cleanHex.Substring(4).Trim() : cleanHex.Trim();
            string[] toks = hexCmd.Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
            if (toks.Length < 5 || toks[0] != "53") return;

            // Map command to Address_Data.xlsx section start column:
            // 1 = HK Data, 6 = ADCS, 11 = Camera, 16 = EPDM, 21 = Digipeater
            int colStart = 1;
            string mcu = toks[1];
            string op1 = toks[3];
            string op2 = toks[4];
            if (mcu == "03" || mcu == "06" || op2 == "F8" || op2 == "FC") colStart = 6;       // ADCS
            else if (mcu == "04" || mcu == "09" || mcu == "0A" || op2 == "F5" || op2 == "F6" || (op1 == "D3" && (op2 == "F2" || op2 == "F3"))) colStart = 11; // Camera
            else if (mcu == "05" || mcu == "07" || mcu == "08" || op2 == "F7") colStart = 16; // EPDM
            else if (mcu == "02" || op2 == "F9") colStart = 21;                               // Digipeater

            string pktCountStr = "";
            if (toks.Length >= 13 &&
                int.TryParse(toks[11] + toks[12], NumberStyles.HexNumber, CultureInfo.InvariantCulture, out int pkts) &&
                pkts > 0)
            {
                pktCountStr = pkts.ToString(CultureInfo.InvariantCulture);
            }

            string ts = "#(" + DateTime.Now.ToString("yyyy/MM/dd HH:mm:ss") + ")";
            Task.Run(() =>
            {
                lock (_addressExcelLock)
                {
                    try
                    {
                        string folderPathAddr = ResolveStorageDir("ADDRESS_DETAILS");
                        string absolutePathAddr = Path.Combine(folderPathAddr, "Address_Data.xlsx");
                        if (!File.Exists(absolutePathAddr)) return;

                        ExcelPackage.LicenseContext = OfficeOpenXml.LicenseContext.NonCommercial;
                        using (var package = new ExcelPackage(new FileInfo(absolutePathAddr)))
                        {
                            ExcelWorksheet ws = package.Workbook.Worksheets["Address_Information"] ?? (package.Workbook.Worksheets.Count > 0 ? package.Workbook.Worksheets[0] : null);
                            if (ws == null) return;

                            int nextRow = 3;
                            while (ws.Cells[nextRow, colStart].Value != null ||
                                   ws.Cells[nextRow, colStart + 1].Value != null ||
                                   ws.Cells[nextRow, colStart + 2].Value != null)
                            {
                                nextRow++;
                            }

                            ws.Cells[nextRow, colStart].Value = (nextRow - 2).ToString(CultureInfo.InvariantCulture);
                            ws.Cells[nextRow, colStart + 1].Value = ts;
                            ws.Cells[nextRow, colStart + 2].Value = hexCmd;
                            if (!string.IsNullOrEmpty(pktCountStr))
                            {
                                ws.Cells[nextRow, colStart + 3].Value = pktCountStr;
                            }
                            package.Save();
                        }
                    }
                    catch { }
                }
            });
        }

        private string GetOrCreateAutoSaveSessionFolder()
        {
            if (string.IsNullOrEmpty(autoSaveSessionFolder))
            {
                string baseDir = ResolveStorageDir("EXCEL_EXPORTS");
                autoSaveSessionFolder = Path.Combine(baseDir, "GS_Session_" + dtAppStart.ToString("yyyyMMdd_HHmmss"));
            }
            if (!Directory.Exists(autoSaveSessionFolder))
            {
                Directory.CreateDirectory(autoSaveSessionFolder);
            }
            return autoSaveSessionFolder;
        }

        private void MarkExcelDirtyAndRefreshCounter()
        {
            autoSaveDirty = true;
            if (this.IsDisposed || !this.IsHandleCreated) return;
            if (this.InvokeRequired)
            {
                try { this.BeginInvoke(new MethodInvoker(RefreshRxCounterLabel)); } catch { }
            }
            else
            {
                RefreshRxCounterLabel();
            }
        }

        private void RefreshRxCounterLabel()
        {
            try
            {
                sessionExcelLogger.GetCounts(out int axOk, out int axFail, out int cwCnt, out int hkCnt, out int camCnt, out int adcsCnt, out int epdmCnt, out int lostTot);
                int totalAx = axOk + axFail;
                if (totalAx > 0 || cwCnt > 0 || ackReceivedCount > 0 || nackReceivedCount > 0)
                {
                    receivedPacketsLabel.Text = $"AX.25: {axOk} (Fail:{axFail}) | ACK: {ackReceivedCount} | NACK: {nackReceivedCount} | CW: {cwCnt} | Lost: {lostTot}";
                }
                else
                {
                    receivedPacketsLabel.Text = $"AX.25: 0 | ACK: 0 | NACK: 0 | CW: 0 | Lines: {receivedPacketNumber}";
                }
                if (lblCurrentPktStats != null)
                {
                    lblCurrentPktStats.Text = $"Cur RX: {curDownloadRxPkts}/{curDownloadTotalPkts} | Cur Lost: {curDownloadLostPkts}";
                }
                if (SaveReceiveDataButton != null && (totalAx > 0 || cwCnt > 0 || receivedPacketNumber > 0))
                {
                    SaveReceiveDataButton.Enabled = true;
                }
            }
            catch { }
        }

        private void AutoSaveExcelTimer_Tick(object sender, EventArgs e)
        {
            if (chkAutoSaveExcel == null || !chkAutoSaveExcel.Checked) return;
            if (!autoSaveDirty || autoSaveInProgress || !sessionExcelLogger.HasAnyData()) return;

            autoSaveDirty = false;
            autoSaveInProgress = true;
            string folder = GetOrCreateAutoSaveSessionFolder();
            string consoleText = "";
            try { consoleText = RxDataTextBox != null ? RxDataTextBox.Text : ""; } catch { }

            Task.Run(() =>
            {
                try
                {
                    sessionExcelLogger.ExportAllToFolder(folder, consoleText);
                }
                catch (Exception ex)
                {
                    Console.WriteLine("[AUTO-EXCEL] Error: " + ex.Message);
                }
                finally
                {
                    autoSaveInProgress = false;
                }
            });
        }

        private void btnSaveAllExcel_Click(object sender, EventArgs e)
        {
            try
            {
                string defaultBase = ResolveStorageDir("EXCEL_EXPORTS");
                string chosenParent = defaultBase;

                using (var fbd = new FolderBrowserDialog())
                {
                    fbd.Description = "Select folder where ONE session folder with ALL separate Excel (.xlsx) files will be saved";
                    fbd.SelectedPath = defaultBase;
                    fbd.ShowNewFolderButton = true;
                    if (fbd.ShowDialog(this) != DialogResult.OK)
                    {
                        return;
                    }
                    if (!string.IsNullOrWhiteSpace(fbd.SelectedPath))
                    {
                        chosenParent = fbd.SelectedPath;
                    }
                }

                string folderName = "GS_Excel_" + DateTime.UtcNow.ToString("yyyyMMdd_HHmmss");
                string exportDir = Path.Combine(chosenParent, folderName);
                string rawConsole = RxDataTextBox != null ? RxDataTextBox.Text : "";

                ExportFolderResult res = sessionExcelLogger.ExportAllToFolder(exportDir, rawConsole);

                var sb = new StringBuilder();
                sb.AppendLine("All received data saved into ONE folder as separate Excel (.xlsx) files:");
                sb.AppendLine();
                sb.AppendLine(res.FolderPath);
                sb.AppendLine();
                sb.AppendLine("Summary:");
                sb.AppendLine($"  • Raw G3RUH AX.25 Frames : {res.RawAx25Count} (CRC Fail: {res.RawAx25CrcFailCount})");
                sb.AppendLine($"  • CW Beacons             : {res.CwCount}");
                sb.AppendLine($"  • HK Telemetry Packets   : {res.HkCount}");
                sb.AppendLine($"  • Camera Chunks          : {res.CameraChunkCount}");
                sb.AppendLine($"  • ADCS Packets / Samples : {res.AdcsPacketCount} / {res.AdcsSampleCount}");
                sb.AppendLine($"  • EPDM Packets / Samples : {res.EpdmPacketCount} / {res.EpdmSampleCount}");
                sb.AppendLine($"  • Total Detected Loss    : {res.TotalDetectedLoss}");
                sb.AppendLine();
                sb.AppendLine("Files created:");
                foreach (var f in res.CreatedFiles)
                {
                    sb.AppendLine("  - " + Path.GetFileName(f));
                }
                sb.AppendLine();
                sb.AppendLine("Open folder now?");

                DialogResult dr = MessageBox.Show(sb.ToString(), "Excel Export Complete", MessageBoxButtons.YesNo, MessageBoxIcon.Information);
                if (dr == DialogResult.Yes)
                {
                    try
                    {
                        Process.Start(new ProcessStartInfo { FileName = res.FolderPath, UseShellExecute = true });
                    }
                    catch (Exception ex)
                    {
                        Console.WriteLine("Could not open export folder: " + ex.Message);
                    }
                }
            }
            catch (Exception ex)
            {
                MessageBox.Show($"Error saving Excel files:\n{ex.Message}", "Excel Export Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }

        private delegate void AddRxDataDelegate(string data);
        private void AddRxData(string data)
        {
            this.RxDataTextBox.AppendText(data);
            receivedPacketNumber += (data.Split('\n').Length - 1);
            RefreshRxCounterLabel();
        }


        private void ClearRxDataButton_Click(object sender, EventArgs e)
        {
            receivedPacketNumber = 0;
            ackReceivedCount = 0;
            nackReceivedCount = 0;
            curDownloadRxPkts = 0;
            curDownloadTotalPkts = 0;
            curDownloadLostPkts = 0;
            RxDataTextBox.Text = "";
            RefreshRxCounterLabel();
        }
        private void SaveReceiveDataButton_Click(object sender, EventArgs e)
        {
            try
            {
                savingRootPath = GetSafeSavingRootPath();
                string rawRxData = RxDataTextBox.Text;

                DateTime dt = DateTime.UtcNow;
                string time = dt.ToString("yyyyMMdd_HHmmss");
                string folderPath = System.IO.Path.Combine(savingRootPath, time + "_GS_Session");

                if (!Directory.Exists(folderPath))
                {
                    Directory.CreateDirectory(folderPath);
                }

                string fileName = time + "_LOG_raw.txt";
                string absolutePath = System.IO.Path.Combine(folderPath, fileName);
                File.WriteAllText(absolutePath, rawRxData, Encoding.UTF8);

                ExportFolderResult res = sessionExcelLogger.ExportAllToFolder(folderPath, rawRxData);

                ClearRxDataButton_Click(sender, e);
                sessionExcelLogger.ResetSession();
                autoSaveSessionFolder = null;
                autoSaveDirty = false;
                RefreshRxCounterLabel();

                DialogResult dialog_result = MessageBox.Show(
                    $"Saved ALL separate Excel files + raw log to ONE folder:\n{folderPath}\n\n" +
                    $"AX.25: {res.RawAx25Count} (CRC Fail: {res.RawAx25CrcFailCount}) | CW: {res.CwCount} | HK: {res.HkCount} | " +
                    $"CAM: {res.CameraChunkCount} | ADCS: {res.AdcsSampleCount} | EPDM: {res.EpdmSampleCount}\n" +
                    $"Total Detected Packet Loss: {res.TotalDetectedLoss}\n\n" +
                    "Click 'OK' to open the folder.",
                    "Session Saved & Cleared",
                    MessageBoxButtons.OKCancel,
                    MessageBoxIcon.Information);

                if (dialog_result == DialogResult.OK)
                {
                    try
                    {
                        Process.Start(new ProcessStartInfo
                        {
                            FileName = folderPath,
                            UseShellExecute = true
                        });
                    }
                    catch (Exception ex)
                    {
                        MessageBox.Show($"Error opening folder: \n {ex.Message}",
                            "Folder Error!",
                            MessageBoxButtons.OK,
                            MessageBoxIcon.Warning
                        );
                        Console.WriteLine($"Error opening folder: {ex.Message}");
                    }
                }
            }
            catch (Exception ex)
            {
                MessageBox.Show($"Error saving session data:\n{ex.Message}", "Save Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }

        private void MainForm_Resize(object sender, EventArgs e)
        {
            LayoutResponsiveControls();
        }

        private void LayoutResponsiveControls()
        {
            if (mainTabControl != null && this.ClientSize.Width > 200 && this.ClientSize.Height > 200)
            {
                int targetW = Math.Max(756, this.ClientSize.Width - mainTabControl.Left - 12);
                int targetH = Math.Max(400, this.ClientSize.Height - mainTabControl.Top - 8);
                if (mainTabControl.Width != targetW || mainTabControl.Height != targetH)
                {
                    mainTabControl.Size = new Size(targetW, targetH);
                }
            }

            if (tabPage1 != null && btn_beacon_parser != null && btn_LOG != null)
            {
                if (Command_HEX != null && isDummyRadioMode)
                {
                    int dummyW = Math.Max(520, tabPage1.ClientSize.Width - Command_HEX.Left - 18);
                    Command_HEX.Size = new Size(dummyW, 48);
                }
                else if (Command_HEX != null && cmbQuickCommand != null)
                {
                    int qcLeft = Command_HEX.Right + 10;
                    int qcWidth = Math.Max(160, tabPage1.ClientSize.Width - qcLeft - 8);
                    cmbQuickCommand.Location = new Point(qcLeft, Command_HEX.Top);
                    cmbQuickCommand.Size = new Size(qcWidth, Command_HEX.Height);
                }
                if (panelCwLive != null)
                {
                    int liveMaxW = Math.Max(140, panelCwLive.Width - 210);
                    if (lblCwMainLive != null) lblCwMainLive.Width = liveMaxW;
                    if (lblCwMainLast != null) lblCwMainLast.Width = liveMaxW;
                }
                if (btnApplyCmdParams != null && lblPktHexPreview != null && TransmitButton != null && cmbAddrPreset != null)
                {
                    int rowTop = cmbAddrPreset.Top;
                    int x = 8;
                    cmbAddrPreset.Location = new Point(x, rowTop);
                    cmbAddrPreset.Width = 122;
                    x = cmbAddrPreset.Right + 6;
                    if (lblSkipPkts != null) { lblSkipPkts.Location = new Point(x, rowTop + 4); x = lblSkipPkts.Right + 4; }
                    if (numSkipPackets != null) { numSkipPackets.Location = new Point(x, rowTop); numSkipPackets.Width = 56; x = numSkipPackets.Right + 6; }
                    if (lblStartAddr != null) { lblStartAddr.Location = new Point(x, rowTop + 4); x = lblStartAddr.Right + 4; }
                    if (txtStartAddr != null) { txtStartAddr.Location = new Point(x, rowTop); txtStartAddr.Width = 80; x = txtStartAddr.Right + 6; }
                    if (lblPktCount != null) { lblPktCount.Location = new Point(x, rowTop + 4); x = lblPktCount.Right + 4; }
                    if (numPacketCount != null) { numPacketCount.Location = new Point(x, rowTop); numPacketCount.Width = 58; x = numPacketCount.Right + 6; }
                    lblPktHexPreview.Location = new Point(x, rowTop + 4);
                    x = lblPktHexPreview.Right + 8;
                    btnApplyCmdParams.Width = 64;
                    btnApplyCmdParams.Location = new Point(x, rowTop - 1);
                }
                Control pnlRsv = tabPage1.Controls["pnlRsvControls"];
                if (Comments != null && pnlRsv != null && pnlRsv.Left > Comments.Left + 60)
                {
                    Comments.Width = pnlRsv.Left - Comments.Left - 10;
                }

                Button[] missionBtns = new Button[]
                {
                    btn_beacon_parser,
                    button_hk_data_parser,
                    button_camera_parser,
                    btn_camera_log_decoder,
                    button_adcs_parser,
                    button_epdm_parser,
                    button_cw_decoder,
                    btn_digipeater_parser,
                    btn_LOG
                };
                int startX = (ReceiveLabel != null) ? (ReceiveLabel.Right + 12) : 200;
                int rightMargin = 8;
                int gap = 6;
                int rowY = (ReceiveLabel != null) ? (ReceiveLabel.Top - 3) : 206;
                if (TransmitButton != null)
                {
                    rowY = Math.Max(rowY, TransmitButton.Bottom + 3);
                }
                int btnH = 26;
                if (RxDataTextBox != null)
                {
                    btnH = Math.Max(22, Math.Min(28, RxDataTextBox.Top - rowY - 3));
                }
                int availW = tabPage1.ClientSize.Width - startX - rightMargin;
                if (availW >= 400)
                {
                    int totalGaps = gap * (missionBtns.Length - 1);
                    int btnW = (availW - totalGaps) / missionBtns.Length;
                    int x = startX;
                    for (int i = 0; i < missionBtns.Length; i++)
                    {
                        Button b = missionBtns[i];
                        if (b == null) continue;
                        int w = (i == missionBtns.Length - 1) ? (tabPage1.ClientSize.Width - rightMargin - x) : btnW;
                        b.Location = new Point(x, rowY);
                        b.Size = new Size(w, btnH);
                        x += w + gap;
                    }
                }
            }
        }

        private void RxDataTextBox_SelectionChanged(object sender, EventArgs e)
        {
        }

        private void RxDataTextBox_TextChanged(object sender, EventArgs e)
        {
        }



        private const uint IMF_DUALFONT = 0x80;
        private const uint WM_USER = 0x0400;
        private const uint EM_SETLANGOPTIONS = WM_USER + 120;
        private const uint EM_GETLANGOPTIONS = WM_USER + 121;

        [System.Runtime.InteropServices.DllImport("USER32.dll")]
        private static extern uint SendMessage(
            System.IntPtr hWnd,
            uint msg,
            uint wParam,
            uint lParam);
        private void NoRichTextChange(RichTextBox RichTextBoxCtrl)
        {
            try
            {
                if (Environment.OSVersion.Platform == PlatformID.Win32NT)
                {
                    uint lParam;
                    lParam = SendMessage(RichTextBoxCtrl.Handle, EM_GETLANGOPTIONS, 0, 0);
                    lParam &= ~IMF_DUALFONT;
                    SendMessage(RichTextBoxCtrl.Handle, EM_SETLANGOPTIONS, 0, lParam);
                }
            }
            catch { }
        }

        private void RxDataTextBox_PreviewKeyDown(object sender, PreviewKeyDownEventArgs e)
        {
        }

        private void RxDataTextBox_VScroll(object sender, EventArgs e)
        {
        }

        private void Coments_Click(object sender, EventArgs e)
        {

        }

        private void Command_HEX_MaskInputRejected(object sender, MaskInputRejectedEventArgs e)
        {
        }

        private void SelectPathButton_Click(object sender, EventArgs e)
        {
            FolderBrowserDialog fbd = new FolderBrowserDialog();

            fbd.Description = "Select saving folder";
            //fbd.SelectedPath = savingFolderPathTextBox.Text;
            if (fbd.ShowDialog(this) == DialogResult.OK)
            {
                Console.WriteLine(fbd.SelectedPath);
                var selPath = fbd.SelectedPath;
                savingRootPath = selPath;
                //savingRootPath = fbd.SelectedPath;
                // savingFolderPathTextBox.Text = savingRootPath;
                savingFolderPathTextBox.Text = System.IO.Path.Combine(selPath, "LOG_DETAILS");
                Properties.Settings.Default.savingPath = savingFolderPathTextBox.Text;
                Properties.Settings.Default.Save();
            }
        }

        private void ReceiveLabel_Click(object sender, EventArgs e)
        {

        }

        private void CommentsLabel_Click(object sender, EventArgs e)
        {

        }

        private void checkBoxAddMissinPacket_CheckedChanged(object sender, EventArgs e)
        {

        }

        private void label8_Click(object sender, EventArgs e)
        {

        }

        private void tabPage2_Click(object sender, EventArgs e)
        {

        }

        private void label13_Click(object sender, EventArgs e)
        {

        }

        private void label15_Click(object sender, EventArgs e)
        {

        }

        private void selectTlePathButton_Click(object sender, EventArgs e)
        {
            //OpenFileDialogクラスのインスタンスを作成
            OpenFileDialog ofd = new OpenFileDialog();

            //はじめのファイル名を指定する
            //はじめに「ファイル名」で表示される文字列を指定する
            ofd.FileName = "tle.txt";
            //[ファイルの種類]に表示される選択肢を指定する
            //指定しないとすべてのファイルが表示される
            ofd.Filter = "TLE file(*.txt)|*.txt|すべてのファイル(*.*)|*.*";
            //タイトルを設定する
            ofd.Title = "Select the TLE file";
            //ダイアログボックスを閉じる前に現在のディレクトリを復元するようにする
            ofd.RestoreDirectory = true;

            //ダイアログを表示する
            if (ofd.ShowDialog() == DialogResult.OK)
            {
                //OKボタンがクリックされたとき、選択されたファイル名を表示する
                Console.WriteLine(ofd.FileName);
                tlePath = ofd.FileName;
                tlePathTextBox.Text = tlePath;
                Properties.Settings.Default.tlePath = tlePath;
                Properties.Settings.Default.Save();
                setSatelliteComboList();
            }
        }

        private void latitudeTextBox_TextChanged(object sender, EventArgs e)
        {
            if (latitudeTextBox.Text == "")
            {
                return;
            }
            try
            {
                latitude = Convert.ToDouble(latitudeTextBox.Text);
                Properties.Settings.Default.latitude = latitude;
                Properties.Settings.Default.Save();
            }
            catch
            {
                latitudeTextBox.Text = latitude.ToString("0.0000");
            }
        }

        private void longitudeTextBox_TextChanged(object sender, EventArgs e)
        {
            if (longitudeTextBox.Text == "")
            {
                return;
            }
            try
            {
                longitude = Convert.ToDouble(longitudeTextBox.Text);
                Properties.Settings.Default.longitude = longitude;
                Properties.Settings.Default.Save();
            }
            catch
            {
                longitudeTextBox.Text = longitude.ToString("0.0000");
            }
        }

        private void heightTextBox_TextChanged(object sender, EventArgs e)
        {
            if (heightTextBox.Text == "")
            {
                return;
            }
            try
            {
                height = Convert.ToDouble(heightTextBox.Text);
                Properties.Settings.Default.height = Convert.ToDouble(heightTextBox.Text);
                Properties.Settings.Default.Save();
            }
            catch
            {
                heightTextBox.Text = height.ToString("0.0");
            }
        }

        private void SatelliteNameComboBox_SelectedIndexChanged(object sender, EventArgs e)
        {
            SatelliteNameComboBoxSub.SelectedIndex = SatelliteNameComboBox.SelectedIndex;
            Command_HEX.Text = "00000000000000000000000000";
            Comments.Text = "None";
            SaveReceiveDataButton.Enabled = true;
            // TransmitButton.Enabled = true;
        }

        private void label21_Click(object sender, EventArgs e)
        {

        }

        private void label20_Click(object sender, EventArgs e)
        {

        }

        private void tabPage3_Click(object sender, EventArgs e)
        {

        }

        private void label27_Click(object sender, EventArgs e)
        {

        }

        private void elevationLabel_Click(object sender, EventArgs e)
        {

        }

        private void civAddressTextBox_TextChanged(object sender, EventArgs e)
        {
            if (civAddressTextBox.Text == "")
            {
                return;
            }
            try
            {
                civAddress = Convert.ToInt32(civAddressTextBox.Text, 16);
                if (civAddress > 255)
                {
                    civAddress = Properties.Settings.Default.CIVaddress;
                    civAddressTextBox.Text = civAddress.ToString("X00");
                }
                Properties.Settings.Default.CIVaddress = civAddress;
                Properties.Settings.Default.Save();
            }
            catch
            {
                civAddressTextBox.Text = civAddress.ToString("X00");
            }

        }

        private void trackingCheckBox_CheckedChanged(object sender, EventArgs e)
        {
        }

        private void RotatorConnectButton_Click(object sender, EventArgs e)
        {
            try
            {
                if (!RotatorPortConnected)
                {
                    RotatorPort.PortName = RotatorPortComboBox.Text;
                    RotatorPort.BaudRate = Convert.ToInt32(RotatorBaudComboBox.SelectedItem);
                    RotatorPort.DataBits = 8;
                    RotatorPort.Parity = Parity.None;
                    RotatorPort.StopBits = StopBits.One;
                    RotatorPort.RtsEnable = true;
                    RotatorPort.Open();
                    RotatorPortConnected = true;
                    RotatorPortComboBox.Enabled = false;
                    RotatorBaudComboBox.Enabled = false;
                    RotatorConnectButton.Text = "DisConnect";
                }
                else
                {
                    RotatorPort.Close();
                    RotatorPortConnected = false;
                    RotatorPortComboBox.Enabled = true;
                    RotatorBaudComboBox.Enabled = true;
                    RotatorConnectButton.Text = "Connect";
                }
            }
            catch (Exception ex)
            {
                DialogResult result = MessageBox.Show(
                             $"Problem in connection to {RotatorPortComboBox.Text}\n{ex.Message}",
                             "Port not found!");
            }
        }

        private void frequencyAddjustValueLavel_Click(object sender, EventArgs e)
        {

        }

        private void buttonPulus500Hz_Click(object sender, EventArgs e)
        {
            freqAddjustValue += 500;
            frequencyAddjustValueLavel.Text = freqAddjustValue.ToString();
        }

        private void buttonMinus500Hz_Click(object sender, EventArgs e)
        {
            freqAddjustValue -= 500;
            frequencyAddjustValueLavel.Text = freqAddjustValue.ToString();
        }

        private void buttonPulus1kHz_Click(object sender, EventArgs e)
        {
            freqAddjustValue += 1000;
            frequencyAddjustValueLavel.Text = freqAddjustValue.ToString();
        }

        private void buttonMinus1kHz_Click(object sender, EventArgs e)
        {
            freqAddjustValue -= 1000;
            frequencyAddjustValueLavel.Text = freqAddjustValue.ToString();
        }

        private void buttonPulus5kHz_Click(object sender, EventArgs e)
        {
            freqAddjustValue += 5000;
            frequencyAddjustValueLavel.Text = freqAddjustValue.ToString();
        }

        private void buttonMinus5kHz_Click(object sender, EventArgs e)
        {
            freqAddjustValue -= 5000;
            frequencyAddjustValueLavel.Text = freqAddjustValue.ToString();
        }

        private void AzHome_TextChanged(object sender, EventArgs e)
        {
            if (azHomeTextBox.Text == "")
            {
                return;
            }
            try
            {
                azHomeValue = Convert.ToDouble(azHomeTextBox.Text);
                Properties.Settings.Default.azHome = azHomeValue;
                Properties.Settings.Default.Save();
            }
            catch
            {
                azHomeTextBox.Text = azHomeValue.ToString("0.0");
            }

        }

        private void elHomeTextBox_TextChanged(object sender, EventArgs e)
        {
            if (elHomeTextBox.Text == "")
            {
                return;
            }
            try
            {
                elHomeValue = Convert.ToDouble(elHomeTextBox.Text);
                Properties.Settings.Default.elHome = elHomeValue;
                Properties.Settings.Default.Save();
            }
            catch
            {
                elHomeTextBox.Text = elHomeValue.ToString("0.0");
            }

        }

        private void rotatorModelComboBox_SelectedIndexChanged(object sender, EventArgs e)
        {
            Properties.Settings.Default.rotatorModel = rotatorModelComboBox.SelectedIndex;
            Properties.Settings.Default.Save();

        }

        private void RefleshButton_Click(object sender, EventArgs e)
        {
            if (!TncPortConnected && !RadioPortConnected && !RotatorPortConnected)
            {
                //Add port list into each COM port ComboBox (includes /dev/ttyACM* STM32 NUCLEO VCP on Linux)
                List<string> ports = GetAvailableSerialPorts();
                TncPortComboBox.Items.Clear();
                RadioPortComboBox.Items.Clear();
                RotatorPortComboBox.Items.Clear();
                TncPortComboBox.Items.Add(PlutoSdrLink.DisplayPortName);
                foreach (string port in ports)
                {
                    TncPortComboBox.Items.Add(port);
                    RadioPortComboBox.Items.Add(port);
                    RotatorPortComboBox.Items.Add(port);
                }

                // Prefer selecting detected STM32 NUCLEO / USB serial port if present
                int preferredTncIdx = 0;
                for (int idx = 1; idx < TncPortComboBox.Items.Count; idx++)
                {
                    string p = TncPortComboBox.Items[idx].ToString();
                    if (p.IndexOf("ttyACM", StringComparison.OrdinalIgnoreCase) >= 0 ||
                        p.IndexOf("ttyUSB", StringComparison.OrdinalIgnoreCase) >= 0 ||
                        p.IndexOf("usbmodem", StringComparison.OrdinalIgnoreCase) >= 0 ||
                        p.IndexOf("usbserial", StringComparison.OrdinalIgnoreCase) >= 0 ||
                        p.StartsWith("COM", StringComparison.OrdinalIgnoreCase))
                    {
                        preferredTncIdx = idx;
                        break;
                    }
                }
                if (TncPortComboBox.Items.Count >= 1)
                {
                    TncPortComboBox.SelectedIndex = preferredTncIdx;
                }

                //Number of COM port is more than 2 -> Radio COM port is enabled
                if (RadioPortComboBox.Items.Count >= 2)
                {
                    RadioPortComboBox.SelectedIndex = 1;
                }

                //Number of COM port is more than 3 -> Rotator COM port is enabled
                if (RotatorPortComboBox.Items.Count >= 3)
                {
                    RotatorPortComboBox.SelectedIndex = 2;
                }

            }
            else
            {
                MessageBox.Show("Please disconnect all com port");
            }
        }

        private void btn_clear_Click(object sender, EventArgs e)
        {
            SaveReceiveDataButton.Enabled = false;
            ClearRxDataButton_Click(sender, e);
        }

        private void button1_Click_1(object sender, EventArgs e)
        {
            if (mTCallSign.Enabled == false)
            {
                mTCallSign.Enabled = true;
            }
            else if (mTCallSign.Enabled == true)
            {
                mTCallSign.Enabled = false;
            }
        }

        private void mTCallSign_TextChanged(object sender, EventArgs e)
        {
            Properties.Settings.Default.callsign = mTCallSign.Text;
            Properties.Settings.Default.Save();

            try
            {
                if (digipeaterWindow == null || digipeaterWindow.IsDisposed)
                {

                }
                else
                {
                    digipeaterWindow.MaskedTextBox_SourceCallSign.Text = Properties.Settings.Default.callsign;
                }
            }
            catch (Exception ex)
            {

            }
        }

        private void btn_beacon_parser_Click(object sender, EventArgs e)
        {
            if (inputDialogBeacon == null || inputDialogBeacon.IsDisposed)
            {
                inputDialogBeacon = new inputDialogBeacon();
                inputDialogBeacon.Show();
            }
            else
            {
                inputDialogBeacon.BringToFront();
            }
        }

        private void button_hk_data_parser_Click(object sender, EventArgs e)
        {
            if (inputDialogHK == null || inputDialogHK.IsDisposed)
            {
                inputDialogHK = new inputDialogHK();
                inputDialogHK.formMain = this;
                inputDialogHK.Show();
                inputDialogHK.SyncHkLines(hkHistoryLines);
            }
            else
            {
                inputDialogHK.formMain = this;
                inputDialogHK.BringToFront();
            }
        }

        private void InitCameraLogDecoderButton()
        {
            if (tabPage1 == null || button_camera_parser == null || btn_camera_log_decoder != null) return;
            btn_camera_log_decoder = new Button
            {
                Name = "btn_camera_log_decoder",
                Text = "Camera_Log_Decoder",
                Font = button_camera_parser.Font,
                Size = new Size(125, button_camera_parser.Height),
                Location = new Point(button_camera_parser.Right + 4, button_camera_parser.Top),
                UseVisualStyleBackColor = true
            };
            btn_camera_log_decoder.Click += btn_camera_log_decoder_Click;
            tabPage1.Controls.Add(btn_camera_log_decoder);
            btn_camera_log_decoder.BringToFront();
        }

        private void btn_camera_log_decoder_Click(object sender, EventArgs e)
        {
            if (inputDialogCameraLog == null || inputDialogCameraLog.IsDisposed)
            {
                inputDialogCameraLog = new inputDialogCameraLog();
                inputDialogCameraLog.formMain = this;
                inputDialogCameraLog.Show();
                inputDialogCameraLog.SyncCamLogLines(camLogHistoryLines);
            }
            else
            {
                inputDialogCameraLog.formMain = this;
                inputDialogCameraLog.BringToFront();
            }
        }

        private void button_camera_parser_Click(object sender, EventArgs e)
        {
            if (inputDialogCamera == null || inputDialogCamera.IsDisposed)
            {
                inputDialogCamera = new inputDialogCamera();
                inputDialogCamera.formMain = this;
                inputDialogCamera.Show();
                inputDialogCamera.SyncCameraLines(camHistoryLines);
            }
            else
            {
                inputDialogCamera.formMain = this;
                inputDialogCamera.BringToFront();
            }
        }

        private void button_adcs_parser_Click(object sender, EventArgs e)
        {
            if (inputDialogADCS == null || inputDialogADCS.IsDisposed)
            {
                inputDialogADCS = new inputDialogADCS();
                inputDialogADCS.Show();
                foreach (var l in adcsHistoryLines)
                {
                    inputDialogADCS.AppendLiveAdcsLine(l);
                }
            }
            else
            {
                inputDialogADCS.BringToFront();
            }
        }

        private void button_epdm_parser_Click(object sender, EventArgs e)
        {
            if (inputDialogEPDM == null || inputDialogEPDM.IsDisposed)
            {
                inputDialogEPDM = new inputDialogEPDM();
                inputDialogEPDM.Show();
                foreach (var l in epdmHistoryLines)
                {
                    inputDialogEPDM.AppendLiveEpdmLine(l);
                }
            }
            else
            {
                inputDialogEPDM.BringToFront();
            }
        }

        private void button_cw_decoder_Click(object sender, EventArgs e)
        {
            if (inputDialogCW == null || inputDialogCW.IsDisposed)
            {
                inputDialogCW = new inputDialogCW();
                inputDialogCW.OnCwPanelUpdated += (st, col, rssi, live, last) =>
                {
                    if (lblCwMainState != null)
                    {
                        lblCwMainState.Text = st;
                        lblCwMainState.BackColor = col;
                        lblCwMainRssi.Text = rssi;
                        lblCwMainLive.Text = string.IsNullOrEmpty(live) ? "(waiting for Morse)" : live;
                        lblCwMainLast.Text = string.IsNullOrEmpty(last) ? "—" : last;
                    }
                };
                inputDialogCW.Show();
                inputDialogCW.SyncStateFromMain(
                    lblCwMainState.Text,
                    lblCwMainState.BackColor,
                    lblCwMainRssi.Text,
                    lblCwMainLive.Text,
                    lblCwMainLast.Text,
                    cwHistoryLines);
            }
            else
            {
                inputDialogCW.BringToFront();
            }
        }

        private void UpdateMainCwBanner(string stateTxt = null, int? rssi = null, string live = null, string last = null, Color? color = null)
        {
            if (stateTxt != null && lblCwMainState != null)
            {
                lblCwMainState.Text = stateTxt;
                Color bg = color ?? (
                    (stateTxt == "CARRIER" || stateTxt == "DECODED") ? Color.FromArgb(21, 128, 61) :
                    (stateTxt == "KEYING" || stateTxt == "RECEIVING") ? Color.FromArgb(180, 83, 9) :
                    Color.FromArgb(51, 65, 85));
                lblCwMainState.BackColor = bg;
                lblCwMainState.ForeColor = Color.White;
            }
            if (rssi.HasValue && lblCwMainRssi != null)
            {
                lblCwMainRssi.Text = $"RSSI: {rssi.Value} dBm";
            }
            if (live != null && lblCwMainLive != null)
            {
                lblCwMainLive.Text = string.IsNullOrEmpty(live) ? "(waiting for Morse)" : live;
            }
            if (last != null && lblCwMainLast != null)
            {
                lblCwMainLast.Text = last;
            }
        }

        private void FeedCwSerialChunk(string chunk)
        {
            if (string.IsNullOrEmpty(chunk)) return;
            cwSerialLineBuffer.Append(chunk);
            string buf = cwSerialLineBuffer.ToString();
            int lastNl = buf.LastIndexOfAny(new char[] { '\r', '\n' });
            if (lastNl >= 0)
            {
                string completePart = buf.Substring(0, lastNl + 1);
                cwSerialLineBuffer.Remove(0, lastNl + 1);
                string[] lines = completePart.Split(new char[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries);
                foreach (var line in lines)
                {
                    ProcessIncomingCwLine(line);
                }
            }
        }

        private static string TailCw120(string s)
        {
            if (string.IsNullOrEmpty(s)) return s;
            return s.Length <= 120 ? s : s.Substring(s.Length - 120);
        }

        private static bool IsNullOrBlankPayloadHex(string line)
        {
            if (string.IsNullOrWhiteSpace(line)) return true;

            string hex = null;
            Match mJson = Regex.Match(line, "\"hex\"\\s*:\\s*\"([0-9a-fA-F\\s]+)\"");
            if (mJson.Success)
            {
                hex = mJson.Groups[1].Value.Replace(" ", "");
            }
            else if (line.IndexOf("[CAMERA-HEX]", StringComparison.OrdinalIgnoreCase) >= 0)
            {
                int idx = line.IndexOf("[CAMERA-HEX]", StringComparison.OrdinalIgnoreCase) + "[CAMERA-HEX]".Length;
                hex = Regex.Replace(line.Substring(idx), @"[^0-9a-fA-F]", "");
            }
            else if (line.IndexOf("[FLASH-HEX]", StringComparison.OrdinalIgnoreCase) >= 0)
            {
                int idx = line.IndexOf("[FLASH-HEX]", StringComparison.OrdinalIgnoreCase) + "[FLASH-HEX]".Length;
                hex = Regex.Replace(line.Substring(idx), @"[^0-9a-fA-F]", "");
            }

            if (string.IsNullOrEmpty(hex) || hex.Length < 4) return false;

            bool allZero = true;
            bool allFf = true;
            for (int i = 0; i < hex.Length; i++)
            {
                char c = char.ToUpperInvariant(hex[i]);
                if (c != '0') allZero = false;
                if (c != 'F') allFf = false;
                if (!allZero && !allFf) return false;
            }
            return true;
        }

        private static string GetMissionNameFromAddr(ulong addr)
        {
            if (addr < 0x02000000UL) return "HK_1";
            if (addr < 0x04000000UL) return "HK_2";
            if (addr < 0x04200000UL) return "ADCS";
            if (addr < 0x04800000UL) return "ADCS_MTQ";
            if (addr < 0x05600000UL) return "CAM_RGB";
            if (addr < 0x06400000UL) return "CAM_NIR";
            if (addr < 0x06800000UL) return "CAM_LOG";
            if (addr < 0x06A00000UL) return "Seek_Ptr";
            if (addr < 0x07200000UL) return "EPDM";
            if (addr < 0x07A00000UL) return "DP_M";
            if (addr < 0x07C00000UL) return "RSV_Table";
            if (addr < 0x07E00000UL) return "Imp_Flags";
            if (addr < 0x08000000UL) return "Part_Size";
            return "FLASH";
        }

        private void TrackMissionDownloadPacket(string mission, int pkt, int total, ulong addr)
        {
            if (pkt <= 0) return;
            ulong strideOffset = (ulong)(pkt - 1) * PacketByteStride;
            ulong computedStart = addr >= strideOffset ? (addr - strideOffset) : addr;
            if (pkt == 1 || mission != dlMissionName || total != dlTotalPkts || (dlReceivedPkts.Count > 0 && computedStart != dlTransferStartAddr))
            {
                dlMissionName = mission;
                dlTotalPkts = total;
                dlTransferStartAddr = computedStart;
                dlReceivedPkts.Clear();
                dlLoggedMissingPkts.Clear();
            }
            else if (dlReceivedPkts.Count == 0)
            {
                dlTransferStartAddr = computedStart;
            }
            dlReceivedPkts.Add(pkt);

            var missingShort = new List<string>();
            int totalMissingSoFar = 0;
            int checkUpTo = (pkt <= total || total == 0) ? pkt : total;
            for (int i = 1; i <= checkUpTo; i++)
            {
                if (!dlReceivedPkts.Contains(i))
                {
                    totalMissingSoFar++;
                    ulong missAddr = dlTransferStartAddr + (ulong)(i - 1) * PacketByteStride;
                    if (missingShort.Count < 4)
                    {
                        missingShort.Add($"#{i}(0x{missAddr:X8})");
                    }
                    if (!dlLoggedMissingPkts.Contains(i))
                    {
                        dlLoggedMissingPkts.Add(i);
                        ulong partBase = GsExcelLogger.ResolvePartitionBase(missAddr, out string partName);
                        uint skip = missAddr >= partBase ? (uint)((missAddr - partBase) / PacketByteStride) : 0u;
                        string missMsg = $"[MISSING PKT] {mission} ({partName}) Pkt #{i}/{total} -> Addr=0x{missAddr:X8} (Skip={skip})";
                        Console.WriteLine(missMsg);
                        if (RxDataTextBox != null && !RxDataTextBox.IsDisposed)
                        {
                            try { RxDataTextBox.AppendText(missMsg + "\n"); } catch { }
                        }
                    }
                }
            }
            if (totalMissingSoFar > missingShort.Count)
            {
                missingShort.Add($"+{totalMissingSoFar - missingShort.Count} more");
            }
            string missStr = missingShort.Count == 0 ? "none" : string.Join(", ", missingShort);
            string prog = $"[{mission}] Pkt #{pkt}/{total} | Rx: {dlReceivedPkts.Count}/{total} | Missing: {missStr}";
            bool done = (total > 0 && dlReceivedPkts.Count >= total);

            curDownloadRxPkts = dlReceivedPkts.Count;
            curDownloadTotalPkts = total;
            curDownloadLostPkts = totalMissingSoFar;
            RefreshRxCounterLabel();

            Console.WriteLine($"[GS DL] {prog} | Addr=0x{addr:X8}");
            UpdateMainCwBanner(
                done ? $"DL {mission} OK" : $"DL {mission}",
                null,
                prog,
                $"Last: {mission} Pkt #{pkt}/{total} @ 0x{addr:X8} ({dlReceivedPkts.Count} rx, {totalMissingSoFar} missed)",
                done ? Color.FromArgb(21, 128, 61) : (totalMissingSoFar > 0 ? Color.FromArgb(180, 83, 9) : Color.FromArgb(37, 99, 235)));
        }

        private void UpdatePongHeader(string statusText, Color statusBg)
        {
            if (lblPongCount != null)
            {
                lblPongCount.Text = $"Pong Received: {pongReceivedCount}  (Ping: {pingSentCount})";
            }
            if (lblPongStatus != null && statusText != null)
            {
                lblPongStatus.Text = statusText;
                lblPongStatus.BackColor = statusBg;
                lblPongStatus.ForeColor = Color.White;
            }
        }

        private void RecordPingSent()
        {
            pingSentCount++;
            sessionExcelLogger.RecordLinkEvent("PING_TX", $"Ping #{pingSentCount} sent (53 01 1D D1 F5 ...)");
            UpdatePongHeader("WAITING", Color.FromArgb(180, 83, 9));
        }

        private void RecordPongReceived(string line)
        {
            DateTime nowUtc = DateTime.UtcNow;
            // PlutoSdrLink emits TEXT:, [SATELLITE-ACK], and JSON lines for one frame;
            // debounce within 1000 ms so one satellite PONG counts as 1 entry.
            if ((nowUtc - lastPongUtc).TotalMilliseconds < 1000.0)
            {
                return;
            }
            lastPongUtc = nowUtc;
            pongReceivedCount++;

            string cleanMsg = line.Trim();
            Match mJson = Regex.Match(cleanMsg, "\"msg\"\\s*:\\s*\"([^\"]+)\"");
            if (mJson.Success)
            {
                cleanMsg = mJson.Groups[1].Value.Trim();
            }
            else if (cleanMsg.IndexOf("[SATELLITE-ACK]", StringComparison.OrdinalIgnoreCase) >= 0)
            {
                int idx = cleanMsg.IndexOf("[SATELLITE-ACK]", StringComparison.OrdinalIgnoreCase) + "[SATELLITE-ACK]".Length;
                cleanMsg = cleanMsg.Substring(idx).Trim();
            }
            else if (cleanMsg.StartsWith("TEXT:", StringComparison.OrdinalIgnoreCase))
            {
                cleanMsg = cleanMsg.Substring(5).Trim();
            }
            if (string.IsNullOrWhiteSpace(cleanMsg))
            {
                cleanMsg = "ALIVE! PONG";
            }

            UpdatePongHeader("ALIVE!", Color.FromArgb(21, 128, 61));

            if (PongRxTextBox != null && !PongRxTextBox.IsDisposed)
            {
                string ts = DateTime.Now.ToString("HH:mm:ss");
                PongRxTextBox.AppendText($"{pongReceivedCount}. [{ts}] {cleanMsg}\n");
                PongRxTextBox.SelectionStart = PongRxTextBox.TextLength;
                PongRxTextBox.ScrollToCaret();
            }
        }

        private void btnSendPing_Click(object sender, EventArgs e)
        {
            Command_HEX.Text = "53 01 1D D1 F5 00 00 00 00 00 00 00 01";
            Comments.Text = "Ping Satellite Alive Check (PING -> ALIVE! PONG)";
            var _ = Transmit_async();
        }

        private void btnClearPong_Click(object sender, EventArgs e)
        {
            pingSentCount = 0;
            pongReceivedCount = 0;
            lastPongUtc = DateTime.MinValue;
            if (PongRxTextBox != null && !PongRxTextBox.IsDisposed)
            {
                PongRxTextBox.Clear();
            }
            UpdatePongHeader("IDLE", Color.FromArgb(51, 65, 85));
        }

        public void ProcessIncomingCwLine(string rawLine)
        {
            if (string.IsNullOrWhiteSpace(rawLine)) return;
            string line = rawLine.Trim();

            bool recordedPacket = false;
            try
            {
                recordedPacket = sessionExcelLogger.ProcessIncomingLine(line);
                if (recordedPacket ||
                    line.Contains("\"CWRX\"") || line.Contains("[CW DECODED]") ||
                    line.Contains("[CW TLM-") || line.Contains("\"type\":\"HK\"") ||
                    line.Contains("\"type\":\"CAMERA\"") || line.Contains("[FLASH-HEX]") ||
                    line.Contains("[GS-AX25-HEX]") || line.Contains("DECODE FAILED"))
                {
                    MarkExcelDirtyAndRefreshCounter();
                }
            }
            catch { }

            bool isTxEcho = line.StartsWith(">>>", StringComparison.Ordinal) ||
                            line.IndexOf("[PLUTO TX]", StringComparison.OrdinalIgnoreCase) >= 0 ||
                            line.IndexOf("[UPLINK]", StringComparison.OrdinalIgnoreCase) >= 0 ||
                            line.IndexOf("CMD:", StringComparison.OrdinalIgnoreCase) >= 0;

            bool isPongLine = !isTxEcho &&
                              (line.IndexOf("ALIVE!", StringComparison.OrdinalIgnoreCase) >= 0 ||
                               line.IndexOf("PONG", StringComparison.OrdinalIgnoreCase) >= 0);

            if (isPongLine)
            {
                EnqueueGmskPacketSound();
                RecordPongReceived(line);
                return;
            }

            bool isCwLine = line.Contains("\"CWRX\"") || line.Contains("\"CWSIG\"") ||
                            line.Contains("\"CWCAR\"") || line.Contains("\"CWCHAR\"") ||
                            line.Contains("[CW DECODED]") || line.Contains("[CW]") ||
                            line.Contains("[CW TLM-1]") || line.Contains("[CW TLM-2]") ||
                            line.Contains("9NS2S2") || line.Contains("NEPAL");

            if (!isCwLine && !isTxEcho &&
                (recordedPacket || line.Contains("[GS-AX25-HEX]") || line.Contains("\"type\":\"HK\"") ||
                 line.Contains("\"type\":\"CAMERA\"") || line.Contains("[FLASH-HEX]")))
            {
                EnqueueGmskPacketSound();
            }

            if (isCwLine)
            {
                cwHistoryLines.Add(line);
                if (cwHistoryLines.Count > 500) cwHistoryLines.RemoveAt(0);
            }

            if (inputDialogCW != null && !inputDialogCW.IsDisposed)
            {
                inputDialogCW.FeedLine(line);
            }

            bool isAckLine = !isTxEcho &&
                             ((line.IndexOf("\"type\":\"ACK\"", StringComparison.OrdinalIgnoreCase) >= 0) ||
                              (line.IndexOf("[SATELLITE-ACK]", StringComparison.OrdinalIgnoreCase) >= 0));

            // Detect Satellite NACK (Null Command / Empty or Null Flash Read rejection)
            bool isNackLine = !isTxEcho &&
                              ((line.IndexOf("\"type\":\"NACK\"", StringComparison.OrdinalIgnoreCase) >= 0) ||
                               (line.IndexOf("[SATELLITE-NACK]", StringComparison.OrdinalIgnoreCase) >= 0));

            if (isAckLine)
            {
                RecordAckReceived();
            }
            if (isNackLine)
            {
                RecordNackReceived();
                if (inputDialogHK != null && !inputDialogHK.IsDisposed)
                {
                    inputDialogHK.AppendLiveHkLine(line);
                }
                if (inputDialogCamera != null && !inputDialogCamera.IsDisposed)
                {
                    inputDialogCamera.AppendLiveCameraLine(line);
                }
                if (inputDialogCameraLog != null && !inputDialogCameraLog.IsDisposed)
                {
                    inputDialogCameraLog.AppendLiveCamLogLine(line);
                }
            }

            // Track active FLASH / CAMERA / HK packet progress (pkt # / total) from GS JSON
            if (line.IndexOf("\"type\":\"FLASH\"", StringComparison.OrdinalIgnoreCase) >= 0 ||
                line.IndexOf("\"type\":\"CAMERA\"", StringComparison.OrdinalIgnoreCase) >= 0 ||
                line.IndexOf("\"type\":\"HK\"", StringComparison.OrdinalIgnoreCase) >= 0)
            {
                bool isCamJson = line.IndexOf("\"type\":\"CAMERA\"", StringComparison.OrdinalIgnoreCase) >= 0;
                Match mAddr = Regex.Match(line, "\"addr\"\\s*:\\s*(\\d+)");
                Match mOff = Regex.Match(line, "\"offset\"\\s*:\\s*(\\d+)");
                if (mAddr.Success && ulong.TryParse(mAddr.Groups[1].Value, out ulong parsedAddr))
                {
                    lastFlashAddr = parsedAddr;
                }
                else if (isCamJson && mOff.Success && uint.TryParse(mOff.Groups[1].Value, out uint parsedOff))
                {
                    lastFlashAddr = (activeCamStartAddr >= 0x04800000UL && activeCamStartAddr < 0x06800000UL)
                        ? (activeCamStartAddr + parsedOff)
                        : GsExcelLogger.ResolveCameraFlashAddress(parsedOff, sessionExcelLogger.ActiveCameraPartitionBase);
                }
                Match mPkt = Regex.Match(line, "\"pkt\"\\s*:\\s*(\\d+)");
                Match mTot = Regex.Match(line, "\"total\"\\s*:\\s*(\\d+)");
                if (mPkt.Success && mTot.Success &&
                    int.TryParse(mPkt.Groups[1].Value, out int pktNum) &&
                    int.TryParse(mTot.Groups[1].Value, out int totNum))
                {
                    string mName = isCamJson
                        ? (sessionExcelLogger.ActiveCameraPartitionBase == 0x05600000UL ? "CAM_NIR" : "CAM_RGB")
                        : (line.IndexOf("\"type\":\"HK\"", StringComparison.OrdinalIgnoreCase) >= 0
                            ? "HK"
                            : GetMissionNameFromAddr(lastFlashAddr));
                    TrackMissionDownloadPacket(mName, pktNum, totNum, lastFlashAddr);

                    if (lastFlashAddr >= 0x06A00000UL && lastFlashAddr < 0x07200000UL)
                    {
                        epdmHistoryLines.Add(line);
                        if (epdmHistoryLines.Count > 1000) epdmHistoryLines.RemoveAt(0);
                        if (inputDialogEPDM != null && !inputDialogEPDM.IsDisposed)
                        {
                            inputDialogEPDM.AppendLiveEpdmLine(line);
                        }
                    }
                    else if (lastFlashAddr >= 0x04000000UL && lastFlashAddr < 0x04800000UL)
                    {
                        adcsHistoryLines.Add(line);
                        if (adcsHistoryLines.Count > 1000) adcsHistoryLines.RemoveAt(0);
                        if (inputDialogADCS != null && !inputDialogADCS.IsDisposed)
                        {
                            inputDialogADCS.AppendLiveAdcsLine(line);
                        }
                    }
                    else if (lastFlashAddr >= 0x06400000UL && lastFlashAddr < 0x06800000UL)
                    {
                        camLogHistoryLines.Add(line);
                        if (camLogHistoryLines.Count > 1000) camLogHistoryLines.RemoveAt(0);
                        if (inputDialogCameraLog != null && !inputDialogCameraLog.IsDisposed)
                        {
                            inputDialogCameraLog.AppendLiveCamLogLine(line);
                        }
                    }
                    else if (lastFlashAddr >= 0x04800000UL && lastFlashAddr < 0x06400000UL)
                    {
                        camHistoryLines.Add(line);
                        if (camHistoryLines.Count > 1000) camHistoryLines.RemoveAt(0);
                        if (inputDialogCamera != null && !inputDialogCamera.IsDisposed)
                        {
                            inputDialogCamera.AppendLiveCameraLine(line);
                        }
                    }
                }
            }
            else if (line.IndexOf("off=0x", StringComparison.OrdinalIgnoreCase) >= 0)
            {
                Match mOff = Regex.Match(line, "off=0x([0-9a-fA-F]+)", RegexOptions.IgnoreCase);
                if (mOff.Success)
                {
                    try { lastFlashAddr = Convert.ToUInt64(mOff.Groups[1].Value, 16); } catch { }
                }
            }

            // Detect EPDM / ADCS flash chunks
            bool isFlashHexLine = line.IndexOf("[FLASH-HEX]", StringComparison.OrdinalIgnoreCase) >= 0;
            bool isEpdmAddr = (lastFlashAddr >= 0x06A00000UL && lastFlashAddr < 0x07200000UL);
            bool hasEpdmMagic = isFlashHexLine &&
                                (line.IndexOf("45 50 44 4D", StringComparison.OrdinalIgnoreCase) >= 0 ||
                                 line.IndexOf("4550444D", StringComparison.OrdinalIgnoreCase) >= 0);
            bool isAdcsAddr = (lastFlashAddr >= 0x04000000UL && lastFlashAddr < 0x04800000UL);
            bool hasAdcsMagic = isFlashHexLine &&
                                (line.IndexOf("41 44 43 53", StringComparison.OrdinalIgnoreCase) >= 0 ||
                                 line.IndexOf("41444353", StringComparison.OrdinalIgnoreCase) >= 0);

            if (isFlashHexLine && !plutoSdrConnected)
            {
                try
                {
                    int hIdx = line.IndexOf("[FLASH-HEX]", StringComparison.OrdinalIgnoreCase) + "[FLASH-HEX]".Length;
                    string hexStr = line.Substring(hIdx).Replace(" ", "").Trim();
                    if (hexStr.Length >= 32 && (hexStr.Length % 2) == 0)
                    {
                        byte[] raw = new byte[hexStr.Length / 2];
                        for (int bi = 0; bi < raw.Length; bi++)
                            raw[bi] = Convert.ToByte(hexStr.Substring(bi * 2, 2), 16);
                        string sysDec = GsExcelLogger.TryDecodeSystemFlashSummary(lastFlashAddr, raw);
                        if (!string.IsNullOrEmpty(sysDec))
                        {
                            this.RxDataTextBox.AppendText($"[DECODED] {sysDec}\n");
                        }
                    }
                }
                catch { }
            }

            if (isFlashHexLine && (isEpdmAddr || hasEpdmMagic))
            {
                if (!IsNullOrBlankPayloadHex(line))
                {
                    epdmHistoryLines.Add(line);
                    if (epdmHistoryLines.Count > 1000) epdmHistoryLines.RemoveAt(0);
                    if (inputDialogEPDM != null && !inputDialogEPDM.IsDisposed)
                    {
                        inputDialogEPDM.AppendLiveEpdmLine(line);
                    }
                }
            }
            else if (isFlashHexLine && (isAdcsAddr || hasAdcsMagic))
            {
                if (!IsNullOrBlankPayloadHex(line))
                {
                    adcsHistoryLines.Add(line);
                    if (adcsHistoryLines.Count > 1000) adcsHistoryLines.RemoveAt(0);
                    if (inputDialogADCS != null && !inputDialogADCS.IsDisposed)
                    {
                        inputDialogADCS.AppendLiveAdcsLine(line);
                    }
                }
            }
            else if (isFlashHexLine && (lastFlashAddr >= 0x06400000UL && lastFlashAddr < 0x06800000UL))
            {
                if (!IsNullOrBlankPayloadHex(line))
                {
                    camLogHistoryLines.Add(line);
                    if (camLogHistoryLines.Count > 1000) camLogHistoryLines.RemoveAt(0);
                    if (inputDialogCameraLog != null && !inputDialogCameraLog.IsDisposed)
                    {
                        inputDialogCameraLog.AppendLiveCamLogLine(line);
                    }
                }
            }
            else if (isFlashHexLine && (lastFlashAddr >= 0x04800000UL && lastFlashAddr < 0x06400000UL))
            {
                // CAM_RGB / CAM_NIR flash download — do not pollute HK history
                if (!IsNullOrBlankPayloadHex(line))
                {
                    camHistoryLines.Add(line);
                    if (camHistoryLines.Count > 1000) camHistoryLines.RemoveAt(0);
                    if (inputDialogCamera != null && !inputDialogCamera.IsDisposed)
                    {
                        inputDialogCamera.AppendLiveCameraLine(line);
                    }
                }
            }
            else
            {
                // Capture and forward live HK telemetry packets ({"type":"HK",...} or [FLASH-HEX])
                bool isHkLine = (line.IndexOf("\"type\":\"HK\"", StringComparison.OrdinalIgnoreCase) >= 0) ||
                                isFlashHexLine;
                if (isHkLine)
                {
                    if (IsNullOrBlankPayloadHex(line))
                    {
                        Console.WriteLine("[REJECTED] Null/blank HK flash packet ignored.");
                    }
                    else
                    {
                        hkHistoryLines.Add(line);
                        if (hkHistoryLines.Count > 500) hkHistoryLines.RemoveAt(0);
                        if (inputDialogHK != null && !inputDialogHK.IsDisposed)
                        {
                            inputDialogHK.AppendLiveHkLine(line);
                        }
                    }
                }
            }

            // Capture and forward live Camera chunks ({"type":"CAMERA",...} or [CAMERA-HEX])
            bool isCamLine = (line.IndexOf("\"type\":\"CAMERA\"", StringComparison.OrdinalIgnoreCase) >= 0) ||
                             (line.IndexOf("[CAMERA-HEX]", StringComparison.OrdinalIgnoreCase) >= 0);
            if (isCamLine)
            {
                if (IsNullOrBlankPayloadHex(line))
                {
                    Console.WriteLine("[REJECTED] Null/blank Camera flash chunk ignored.");
                }
                else
                {
                    bool isCamLogLine = line.IndexOf("CAD8", StringComparison.OrdinalIgnoreCase) >= 0 ||
                                        line.IndexOf("CA D8", StringComparison.OrdinalIgnoreCase) >= 0 ||
                                        (lastFlashAddr >= 0x06400000UL && lastFlashAddr < 0x06800000UL);
                    if (isCamLogLine)
                    {
                        camLogHistoryLines.Add(line);
                        if (camLogHistoryLines.Count > 1000) camLogHistoryLines.RemoveAt(0);
                        if (inputDialogCameraLog != null && !inputDialogCameraLog.IsDisposed)
                        {
                            inputDialogCameraLog.AppendLiveCamLogLine(line);
                        }
                    }
                    else
                    {
                        camHistoryLines.Add(line);
                        if (camHistoryLines.Count > 1000) camHistoryLines.RemoveAt(0);
                        if (inputDialogCamera != null && !inputDialogCamera.IsDisposed)
                        {
                            inputDialogCamera.AppendLiveCameraLine(line);
                        }
                    }
                }
            }

            // Update main window LIVE CW DECODE panel (matching gs_communicator.py)
            if (line.IndexOf('{') >= 0 && line.EndsWith("}"))
            {
                if (line.Contains("\"CWRX\""))
                {
                    Match m = Regex.Match(line, "\"text\"\\s*:\\s*\"([^\"]*)\"");
                    if (m.Success)
                    {
                        string txt = m.Groups[1].Value.Trim();
                        if (inputDialogCW.IsCwBeaconComplete(txt))
                        {
                            cwAccumMain = txt;
                            UpdateMainCwBanner("DECODED", null, txt, txt, Color.FromArgb(21, 128, 61));
                            if ((DateTime.UtcNow - lastCwCharSoundUtc).TotalSeconds > 2.0)
                            {
                                EnqueueCwMorseSound(txt);
                            }
                        }
                        else
                        {
                            if (txt.Length > cwAccumMain.Length) cwAccumMain = txt;
                            string liveTxt = !string.IsNullOrEmpty(cwAccumMain) ? cwAccumMain : txt;
                            string curLast = lblCwMainLast != null ? lblCwMainLast.Text : "—";
                            bool shouldSetLast = (curLast == "—" || string.IsNullOrEmpty(curLast) || curLast == "(waiting for Morse)");
                            UpdateMainCwBanner("RECEIVING", null, TailCw120(liveTxt), shouldSetLast ? txt : null, Color.FromArgb(180, 83, 9));
                        }
                    }
                    return;
                }
                if (line.Contains("\"CWSIG\""))
                {
                    Match mOn = Regex.Match(line, "\"on\"\\s*:\\s*(\\d+)");
                    Match mRssi = Regex.Match(line, "\"rssi\"\\s*:\\s*(-?\\d+)");
                    bool on = mOn.Success && mOn.Groups[1].Value != "0";
                    int? rssi = mRssi.Success ? (int?)int.Parse(mRssi.Groups[1].Value) : null;
                    UpdateMainCwBanner(on ? "CARRIER" : "IDLE", rssi, null, null, on ? Color.FromArgb(21, 128, 61) : Color.FromArgb(51, 65, 85));
                    return;
                }
                if (line.Contains("\"CWCAR\""))
                {
                    Match mRssi = Regex.Match(line, "\"rssi\"\\s*:\\s*(-?\\d+)");
                    int? rssi = mRssi.Success ? (int?)int.Parse(mRssi.Groups[1].Value) : null;
                    string last = inputDialogCW.IsCwBeaconComplete(cwAccumMain) ? cwAccumMain : null;
                    UpdateMainCwBanner("CARRIER", rssi, null, last, Color.FromArgb(21, 128, 61));
                    return;
                }
                if (line.Contains("\"CWCHAR\""))
                {
                    Match mCh = Regex.Match(line, "\"ch\"\\s*:\\s*\"([^\"]*)\"");
                    if (mCh.Success)
                    {
                        string ch = mCh.Groups[1].Value;
                        string cur = cwAccumMain ?? "";
                        if (inputDialogCW.IsCwBeaconComplete(cur))
                        {
                            UpdateMainCwBanner(null, null, null, cur, null);
                            cur = "";
                        }
                        string curLive = lblCwMainLive != null ? lblCwMainLive.Text : "";
                        if (curLive.StartsWith("[") || curLive.StartsWith("(") || curLive.IndexOf("waiting", StringComparison.OrdinalIgnoreCase) >= 0)
                        {
                            if (string.IsNullOrEmpty(cwAccumMain)) cur = "";
                        }
                        if (ch == " " && (string.IsNullOrEmpty(cur) || cur.EndsWith(" ")))
                        {
                        }
                        else
                        {
                            cur += ch;
                        }
                        cwAccumMain = cur;
                        UpdateMainCwBanner("KEYING", null, TailCw120(cur), null, Color.FromArgb(180, 83, 9));
                        lastCwCharSoundUtc = DateTime.UtcNow;
                        EnqueueCwMorseSound(ch);
                    }
                    return;
                }
            }

            if (line.Contains("[CW DECODED]"))
            {
                string txt = line.Substring(line.IndexOf("[CW DECODED]") + "[CW DECODED]".Length).Trim();
                if (inputDialogCW.IsCwBeaconComplete(txt))
                {
                    cwAccumMain = txt;
                    UpdateMainCwBanner("DECODED", null, txt, txt, Color.FromArgb(21, 128, 61));
                }
                else
                {
                    if (txt.Length > cwAccumMain.Length) cwAccumMain = txt;
                    string liveTxt = !string.IsNullOrEmpty(cwAccumMain) ? cwAccumMain : txt;
                    string curLast = lblCwMainLast != null ? lblCwMainLast.Text : "—";
                    bool shouldSetLast = (curLast == "—" || string.IsNullOrEmpty(curLast) || curLast == "(waiting for Morse)");
                    UpdateMainCwBanner("RECEIVING", null, TailCw120(liveTxt), shouldSetLast ? txt : null, Color.FromArgb(180, 83, 9));
                }
                return;
            }

            if (line.Contains("[CW] Carrier detected"))
            {
                Match m = Regex.Match(line, @"RSSI\s+(-?\d+)");
                int? rssi = m.Success ? (int?)int.Parse(m.Groups[1].Value) : null;
                UpdateMainCwBanner("CARRIER", rssi, null, null, Color.FromArgb(21, 128, 61));
                return;
            }

            if (line.Contains("[CW] Tuning carrier"))
            {
                Match m = Regex.Match(line, @"RSSI\s+(-?\d+)");
                int? rssi = m.Success ? (int?)int.Parse(m.Groups[1].Value) : null;
                string last = inputDialogCW.IsCwBeaconComplete(cwAccumMain) ? cwAccumMain : null;
                UpdateMainCwBanner("CARRIER", rssi, null, last, Color.FromArgb(21, 128, 61));
                return;
            }

            if (line.Contains("[CW TLM-1]") || line.Contains("[CW TLM-2]"))
            {
                UpdateMainCwBanner("DECODED", null, null, null, Color.FromArgb(21, 128, 61));
                return;
            }
        }

        private byte[] ParseCommandHexBytes()
        {
            if (Command_HEX == null) return null;
            string hexOnly = Regex.Replace(Command_HEX.Text ?? "", @"[^0-9a-fA-F]", "");
            if (hexOnly.Length < 26) return null;
            byte[] bytes = new byte[13];
            for (int i = 0; i < 13; i++)
            {
                bytes[i] = Convert.ToByte(hexOnly.Substring(i * 2, 2), 16);
            }
            return bytes;
        }

        private void WriteCommandHexBytes(byte[] bytes)
        {
            if (Command_HEX == null || bytes == null || bytes.Length < 13) return;
            var sb = new StringBuilder(38);
            for (int i = 0; i < 13; i++)
            {
                if (i > 0) sb.Append(' ');
                sb.AppendFormat("{0:X2}", bytes[i]);
            }
            Command_HEX.Text = sb.ToString();
        }

        private static bool TryParseHexAddress(string raw, out uint addr)
        {
            addr = 0;
            if (string.IsNullOrWhiteSpace(raw)) return false;
            string s = raw.Trim();
            if (s.StartsWith("0x", StringComparison.OrdinalIgnoreCase)) s = s.Substring(2);
            s = s.Replace(" ", "").Replace("_", "").Replace("-", "");
            if (s.Length == 0 || s.Length > 8) return false;
            return uint.TryParse(s, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out addr);
        }

        public static int FindPartitionForAddress(uint addr, out uint baseAddr)
        {
            for (int i = 1; i < AddressPresets.Length; i++)
            {
                uint b = AddressPresets[i].Item2;
                uint sz = AddressPresets[i].Item3;
                if (addr >= b && (addr - b) < sz)
                {
                    baseAddr = b;
                    return i;
                }
            }
            baseAddr = 0u;
            return 0; // Custom
        }

        private void SelectMatchingAddressPresetAndSkip(uint addr, bool forceUpdateSkip)
        {
            uint baseAddr;
            int matchIdx = FindPartitionForAddress(addr, out baseAddr);
            if (cmbAddrPreset != null && matchIdx >= 0 && matchIdx < cmbAddrPreset.Items.Count)
            {
                if (cmbAddrPreset.SelectedIndex != matchIdx)
                {
                    cmbAddrPreset.SelectedIndex = matchIdx;
                }
            }
            if (numSkipPackets != null && (forceUpdateSkip || (!numSkipPackets.Focused && !numSkipPackets.ContainsFocus)))
            {
                uint skip = matchIdx > 0 ? ((addr - baseAddr) / PacketByteStride) : 0u;
                decimal v = Math.Min(numSkipPackets.Maximum, Math.Max(numSkipPackets.Minimum, (decimal)skip));
                if (numSkipPackets.Value != v)
                {
                    numSkipPackets.Value = v;
                }
            }
        }

        private uint GetActiveBaseAddress()
        {
            if (cmbAddrPreset != null && cmbAddrPreset.SelectedIndex > 0 && cmbAddrPreset.SelectedIndex < AddressPresets.Length)
            {
                return AddressPresets[cmbAddrPreset.SelectedIndex].Item2;
            }
            if (txtStartAddr != null && TryParseHexAddress(txtStartAddr.Text, out uint curAddr))
            {
                uint b;
                if (FindPartitionForAddress(curAddr, out b) > 0) return b;
            }
            return 0u;
        }

        private uint ReadCurrentSkipPackets()
        {
            if (numSkipPackets == null) return 0u;
            string txt = numSkipPackets.Text != null ? numSkipPackets.Text.Trim() : "";
            if (uint.TryParse(txt, NumberStyles.Integer, CultureInfo.InvariantCulture, out uint val))
            {
                return Math.Min(131071u, val);
            }
            return (uint)Math.Max(0, (int)numSkipPackets.Value);
        }

        private static bool TryGetCommandPartitionBase(byte[] b, out uint partBase, out uint partSize)
        {
            partBase = 0u;
            partSize = 0u;
            if (b == null || b.Length < 13 || b[0] != 0x53 || b[1] != 0x01 || b[2] != 0x1D)
            {
                return false;
            }
            if ((b[3] == 0xD1 && b[4] == 0xF2) || (b[3] == 0xD3 && b[4] == 0xF3))
            {
                partBase = 0x00000000u; partSize = 32u * 1024u * 1024u; return true; // HK_1
            }
            if ((b[3] == 0xD1 && b[4] == 0xF3) || (b[3] == 0xD3 && b[4] == 0xFA))
            {
                partBase = 0x02000000u; partSize = 32u * 1024u * 1024u; return true; // HK_2
            }
            if ((b[3] == 0xD2 || b[3] == 0xD4) && b[4] == 0xF8)
            {
                partBase = 0x04000000u; partSize = 2u * 1024u * 1024u; return true;  // ADCS Mode 1
            }
            if ((b[3] == 0xD2 || b[3] == 0xD4) && b[4] == 0xFC)
            {
                partBase = 0x04200000u; partSize = 6u * 1024u * 1024u; return true;  // ADCS Mode 2 (ADCS_MTQ)
            }
            if ((b[3] == 0xD2 || b[3] == 0xD4) && b[4] == 0xF5)
            {
                partBase = 0x04800000u; partSize = 14u * 1024u * 1024u; return true; // CAM_RGB
            }
            if ((b[3] == 0xD2 || b[3] == 0xD4) && b[4] == 0xF6)
            {
                partBase = 0x05600000u; partSize = 14u * 1024u * 1024u; return true; // CAM_NIR
            }
            if ((b[3] == 0xD2 || b[3] == 0xD4) && b[4] == 0xF1)
            {
                partBase = 0x06400000u; partSize = 4u * 1024u * 1024u; return true;  // CAM_LOG
            }
            if (b[3] == 0xD3 && b[4] == 0xF0)
            {
                partBase = 0x06800000u; partSize = 2u * 1024u * 1024u; return true;  // Seek_Ptr
            }
            if ((b[3] == 0xD2 || b[3] == 0xD4) && b[4] == 0xF7)
            {
                partBase = 0x06A00000u; partSize = 8u * 1024u * 1024u; return true;  // EPDM
            }
            if ((b[3] == 0xD1 && b[4] == 0xF4) || (b[3] == 0xD3 && b[4] == 0xF4))
            {
                partBase = 0x07A00000u; partSize = 2u * 1024u * 1024u; return true;  // RSV
            }
            if (b[3] == 0xD3 && b[4] == 0xF1)
            {
                partBase = 0x07C00000u; partSize = 2u * 1024u * 1024u; return true;  // Flags
            }
            return false;
        }

        public void SyncQuickEditFieldsFromCommandHex(bool forceOverwriteInputs = false)
        {
            if (syncingCmdFields) return;
            byte[] b = ParseCommandHexBytes();
            if (b == null) return;

            syncingCmdFields = true;
            try
            {
                bool isCamFetchPair = (b[0] == 0x53 && b[1] == 0x04 && b[2] == 0x1D && b[3] == 0xD3 && b[4] == 0xF3);
                uint addr = ((uint)b[7] << 24) | ((uint)b[8] << 16) | ((uint)b[9] << 8) | b[10];
                ushort pkts = isCamFetchPair ? (ushort)(b[5] > 0 ? b[5] : 1) : (ushort)((b[11] << 8) | b[12]);

                uint effectiveAddr = addr;
                if (TryGetCommandPartitionBase(b, out uint cmdPartBase, out uint cmdPartSize) &&
                    cmdPartBase != 0u && addr < cmdPartSize)
                {
                    effectiveAddr = cmdPartBase + addr;
                }

                if (txtStartAddr != null && (forceOverwriteInputs || !txtStartAddr.Focused))
                {
                    txtStartAddr.Text = effectiveAddr.ToString("X8");
                    txtStartAddr.BackColor = SystemColors.Window;
                }
                SelectMatchingAddressPresetAndSkip(effectiveAddr, forceOverwriteInputs);

                if (numPacketCount != null && (forceOverwriteInputs || (!numPacketCount.Focused && !numPacketCount.ContainsFocus)))
                {
                    decimal v = Math.Min(numPacketCount.Maximum, Math.Max(numPacketCount.Minimum, (decimal)pkts));
                    if (numPacketCount.Value != v) numPacketCount.Value = v;
                }
                if (lblPktHexPreview != null)
                {
                    lblPktHexPreview.Text = $"{pkts} [{b[11]:X2} {b[12]:X2}]";
                }
                uint rsvSec = ((uint)b[9] << 24) | ((uint)b[10] << 16) | ((uint)b[11] << 8) | b[12];
                bool rsvCapable = IsReservationCapableCommand(b);
                if (chkRsvAfterTime != null)
                {
                    chkRsvAfterTime.Enabled = rsvCapable;
                    chkRsvAfterTime.Checked = rsvCapable && (rsvSec > 0u);
                }
                if (txtRsvTime != null)
                {
                    txtRsvTime.Enabled = rsvCapable && (rsvSec > 0u);
                    if (forceOverwriteInputs || !txtRsvTime.Focused)
                    {
                        txtRsvTime.Text = rsvCapable ? rsvSec.ToString(CultureInfo.InvariantCulture) : "0";
                        txtRsvTime.BackColor = SystemColors.Window;
                    }
                }
                if (cmbRsvPreset != null)
                {
                    cmbRsvPreset.Enabled = rsvCapable;
                }
                if (lblRsvHexPreview != null)
                {
                    UpdateRsvRealTimeDisplay(b, rsvCapable, rsvSec);
                }
            }
            catch { }
            finally
            {
                syncingCmdFields = false;
            }
        }

        private static bool IsReservationCapableCommand(byte[] b)
        {
            if (b == null || b.Length < 13 || b[0] != 0x53) return false;
            if (b[1] == 0x03 || b[1] == 0x05 || b[1] == 0x06 || b[1] == 0x07 || b[1] == 0x08) return true; // ADCS or EPDM mission
            if ((b[1] == 0x04 || b[1] == 0x09 || b[1] == 0x0A) && b[2] != 0x1D && b[2] != 0x1E) return true; // Camera run (QVGA/VGA, not 1D/1E download/erase)
            return false;
        }

        private static string FormatRunAfterDuration(uint rsvSec)
        {
            if (rsvSec < 60u) return $"{rsvSec}s";
            uint h = rsvSec / 3600u;
            uint m = (rsvSec % 3600u) / 60u;
            uint s = rsvSec % 60u;
            if (h > 0u && m == 0u && s == 0u) return $"{h} hr";
            if (h == 0u && s == 0u) return $"{m} min";
            var parts = new List<string>(3);
            if (h > 0u) parts.Add($"{h}h");
            if (m > 0u) parts.Add($"{m}m");
            if (s > 0u) parts.Add($"{s}s");
            return string.Join(" ", parts);
        }

        private void UpdateRsvRealTimeDisplay(byte[] b, bool rsvCapable, uint rsvSec)
        {
            if (lblRsvHexPreview == null) return;
            if (rsvScheduledActive)
            {
                double remSec = (rsvScheduledRunAt - DateTime.Now).TotalSeconds;
                if (remSec > 0.0)
                {
                    uint rem = (uint)Math.Ceiling(remSec);
                    lblRsvHexPreview.Text = $"After {FormatRunAfterDuration(rem)} ({rsvScheduledRunAt:HH:mm:ss})";
                    lblRsvHexPreview.ForeColor = Color.FromArgb(29, 78, 216);
                }
                else
                {
                    lblRsvHexPreview.Text = $"Started @ {rsvScheduledRunAt:HH:mm:ss}";
                    lblRsvHexPreview.ForeColor = Color.FromArgb(22, 101, 52);
                }
                return;
            }
            if (!rsvCapable || b == null || b.Length < 13)
            {
                lblRsvHexPreview.Text = "Run CMD only";
                lblRsvHexPreview.ForeColor = IsDarkThemeActive ? Color.FromArgb(203, 213, 225) : Color.Black;
                return;
            }
            if (rsvSec == 0u)
            {
                lblRsvHexPreview.Text = "Instant (Now)";
                lblRsvHexPreview.ForeColor = Color.FromArgb(22, 101, 52);
                return;
            }
            lblRsvHexPreview.Text = $"After {FormatRunAfterDuration(rsvSec)}";
            lblRsvHexPreview.ForeColor = Color.FromArgb(29, 78, 216);
        }

        private void InitReservationTimeControls()
        {
            if (tabPage1 == null || Comments == null || TransmitButton == null || txtRsvTime != null) return;

            int rsvPanelW = 426;
            int rightEdge = TransmitButton.Left - 8;
            int rsvLeft = rightEdge - rsvPanelW;
            if (rsvLeft > Comments.Left + 55)
            {
                Comments.Anchor = AnchorStyles.Top | AnchorStyles.Left;
                Comments.Width = rsvLeft - Comments.Left - 8;
            }

            var pnlRsv = new Panel
            {
                Name = "pnlRsvControls",
                Location = new Point(rsvLeft, Comments.Top),
                Size = new Size(rsvPanelW, Math.Max(30, Comments.Height)),
                Anchor = AnchorStyles.Top | AnchorStyles.Right,
                BackColor = Color.Transparent
            };

            int midY = Math.Max(2, (pnlRsv.Height - 25) / 2);

            chkRsvAfterTime = new CheckBox
            {
                AutoSize = false,
                Size = new Size(18, 20),
                Location = new Point(2, midY + 3),
                Name = "chkRsvAfterTime",
                Text = ""
            };
            var lblRsvAfterText = new Label
            {
                AutoSize = true,
                Font = new Font("Microsoft Sans Serif", 9.5F, FontStyle.Bold),
                ForeColor = Color.Black,
                BackColor = Color.Transparent,
                Location = new Point(20, midY + 4),
                Name = "lblRsvAfterText",
                Text = "After:",
                Cursor = Cursors.Hand
            };
            lblRsvAfterText.Click += (s, e) =>
            {
                if (chkRsvAfterTime != null && chkRsvAfterTime.Enabled)
                {
                    chkRsvAfterTime.Checked = !chkRsvAfterTime.Checked;
                }
            };
            chkRsvAfterTime.CheckedChanged += (s, e) =>
            {
                if (syncingCmdFields) return;
                if (chkRsvAfterTime.Checked)
                {
                    if (txtRsvTime != null)
                    {
                        txtRsvTime.Enabled = true;
                        if (txtRsvTime.Text == "0" || string.IsNullOrWhiteSpace(txtRsvTime.Text))
                        {
                            txtRsvTime.Text = lastRsvTimeSec.ToString(CultureInfo.InvariantCulture);
                        }
                    }
                    ApplyReservationTimeToCommand();
                }
                else
                {
                    if (txtRsvTime != null)
                    {
                        txtRsvTime.Enabled = false;
                        txtRsvTime.Text = "0";
                    }
                    ApplyReservationTimeToCommand();
                }
            };

            txtRsvTime = new TextBox
            {
                Font = new Font("Consolas", 10.5F, FontStyle.Bold),
                Location = new Point(68, midY),
                Name = "txtRsvTime",
                Size = new Size(54, 25),
                Text = "0"
            };
            txtRsvTime.TextChanged += (s, e) => ApplyReservationTimeToCommand();

            cmbRsvPreset = new ComboBox
            {
                DropDownStyle = ComboBoxStyle.DropDownList,
                Font = new Font("Microsoft Sans Serif", 9F, FontStyle.Bold),
                Location = new Point(126, midY),
                Name = "cmbRsvPreset",
                Size = new Size(74, 25)
            };
            cmbRsvPreset.Items.AddRange(new object[]
            {
                "Preset",
                "1 min",
                "5 min",
                "10 min",
                "15 min",
                "30 min",
                "1 hr",
                "Last"
            });
            cmbRsvPreset.SelectedIndex = 0;
            cmbRsvPreset.SelectedIndexChanged += (s, e) =>
            {
                if (syncingCmdFields || cmbRsvPreset.SelectedIndex <= 0) return;
                uint presetSec = 0u;
                switch (cmbRsvPreset.SelectedIndex)
                {
                    case 1: presetSec = 60u; break;
                    case 2: presetSec = 300u; break;
                    case 3: presetSec = 600u; break;
                    case 4: presetSec = 900u; break;
                    case 5: presetSec = 1800u; break;
                    case 6: presetSec = 3600u; break;
                    case 7: presetSec = lastRsvTimeSec; break;
                }
                if (chkRsvAfterTime != null && chkRsvAfterTime.Enabled)
                {
                    chkRsvAfterTime.Checked = true;
                }
                if (txtRsvTime != null)
                {
                    txtRsvTime.Text = presetSec.ToString(CultureInfo.InvariantCulture);
                }
                cmbRsvPreset.SelectedIndex = 0;
            };

            lblRsvHexPreview = new Label
            {
                AutoSize = false,
                Font = new Font("Consolas", 10.5F, FontStyle.Bold),
                ForeColor = Color.Black,
                Location = new Point(206, midY + 1),
                Size = new Size(218, 25),
                TextAlign = ContentAlignment.MiddleLeft,
                Name = "lblRsvHexPreview",
                Text = "Instant (Now)"
            };

            pnlRsv.Controls.Add(chkRsvAfterTime);
            pnlRsv.Controls.Add(lblRsvAfterText);
            pnlRsv.Controls.Add(txtRsvTime);
            pnlRsv.Controls.Add(cmbRsvPreset);
            pnlRsv.Controls.Add(lblRsvHexPreview);

            tabPage1.Controls.Add(pnlRsv);
            pnlRsv.BringToFront();

            rsvClockTimer = new System.Windows.Forms.Timer { Interval = 1000 };
            rsvClockTimer.Tick += (s, e) =>
            {
                if (lblRsvHexPreview == null) return;
                byte[] cur = ParseCommandHexBytes();
                bool cap = IsReservationCapableCommand(cur);
                uint sec = (cur != null && cur.Length >= 13)
                    ? (((uint)cur[9] << 24) | ((uint)cur[10] << 16) | ((uint)cur[11] << 8) | cur[12])
                    : 0u;
                UpdateRsvRealTimeDisplay(cur, cap, sec);
            };
            rsvClockTimer.Start();
        }

        private static string FindImageAssetPath(string fileName)
        {
            string[] candidates = new[]
            {
                Path.Combine(Application.StartupPath, "Images", fileName),
                Path.Combine(Application.StartupPath, "OpenBirdsOperation", "Images", fileName),
                Path.Combine(Application.StartupPath, "..", "..", "Images", fileName),
                Path.Combine(Application.StartupPath, "..", "..", "..", "Images", fileName)
            };
            foreach (string p in candidates)
            {
                if (File.Exists(p)) return p;
            }
            return null;
        }

        private void InitFrequencyAndThemeControls()
        {
            if (txtUlFreqMHz != null) return;

            int topShift = 22;
            if (label22 != null) label22.Top += topShift;
            if (mTCallSign != null)
            {
                mTCallSign.Anchor = AnchorStyles.Top | AnchorStyles.Left;
                mTCallSign.Width = 102;
                mTCallSign.Top += topShift;
            }
            if (button1 != null && mTCallSign != null)
            {
                button1.Anchor = AnchorStyles.Top | AnchorStyles.Left;
                button1.Location = new Point(mTCallSign.Right + 6, button1.Location.Y + topShift);
            }
            if (label13 != null) label13.Top += topShift;
            if (azimuthLabel != null) azimuthLabel.Top += topShift;
            if (label15 != null) label15.Top += topShift;
            if (elevationLabel != null) elevationLabel.Top += topShift;
            if (label12 != null) label12.Top += topShift;
            if (freqLabel != null) freqLabel.Top += topShift;
            if (mainTabControl != null)
            {
                mainTabControl.Top += topShift;
                mainTabControl.Height = Math.Max(300, mainTabControl.Height - topShift);
            }

            double initUlMHz = (ulFreq > 1e6 ? ulFreq : 435313000.0) / 1e6;
            double initDlMHz = (dlFreq > 1e6 ? dlFreq : 437375000.0) / 1e6;

            lblUlFreqTitle = new Label
            {
                Text = "UL(MHz):",
                AutoSize = true,
                Font = new Font("Microsoft Sans Serif", 8.25F, FontStyle.Bold),
                Location = new Point(282, 67 + topShift),
                BackColor = Color.Transparent
            };
            txtUlFreqMHz = new TextBox
            {
                Text = initUlMHz.ToString("F6", CultureInfo.InvariantCulture),
                Font = new Font("Consolas", 9F, FontStyle.Bold),
                Location = new Point(342, 63 + topShift),
                Size = new Size(106, 21)
            };

            lblDlFreqTitle = new Label
            {
                Text = "DL(MHz):",
                AutoSize = true,
                Font = new Font("Microsoft Sans Serif", 8.25F, FontStyle.Bold),
                Location = new Point(282, 94 + topShift),
                BackColor = Color.Transparent
            };
            txtDlFreqMHz = new TextBox
            {
                Text = initDlMHz.ToString("F6", CultureInfo.InvariantCulture),
                Font = new Font("Consolas", 9F, FontStyle.Bold),
                Location = new Point(342, 90 + topShift),
                Size = new Size(106, 21)
            };

            btnApplyFreq = new Button
            {
                Text = "Set Freq",
                Font = new Font("Microsoft Sans Serif", 8.25F, FontStyle.Bold),
                Location = new Point(282, 119 + topShift),
                Size = new Size(80, 26),
                BackColor = Color.FromArgb(37, 99, 235),
                ForeColor = Color.White,
                FlatStyle = FlatStyle.Flat
            };
            btnApplyFreq.FlatAppearance.BorderSize = 0;
            btnApplyFreq.Click += (s, e) => ApplyManualFrequencies();

            btnThemeToggle = new Button
            {
                Text = "Dark Mode",
                Font = new Font("Microsoft Sans Serif", 8.25F, FontStyle.Bold),
                Location = new Point(368, 119 + topShift),
                Size = new Size(80, 26),
                BackColor = Color.FromArgb(30, 41, 59),
                ForeColor = Color.White,
                FlatStyle = FlatStyle.Flat
            };
            btnThemeToggle.FlatAppearance.BorderSize = 0;
            btnThemeToggle.Click += (s, e) => ApplyTheme(!isDarkTheme);

            // Taller APN Red & Black header with centered bold red title + sliding multi-script Morse ticker + larger logos
            if (panelOrgHeader != null)
            {
                panelOrgHeader.Height = 72;
                int hdrW = panelOrgHeader.Width;
                if (panelOrgAccent != null)
                {
                    panelOrgAccent.Location = new Point(0, 70);
                    panelOrgAccent.Height = 2;
                }
                if (picOrgBanner != null)
                {
                    picOrgBanner.Visible = true;
                    picOrgBanner.Dock = DockStyle.None;
                    picOrgBanner.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;
                    picOrgBanner.Location = new Point(10, 2);
                    picOrgBanner.Size = new Size(Math.Max(200, hdrW - 210), 42);
                    picOrgBanner.BackColor = Color.Transparent;
                    picOrgBanner.SizeMode = PictureBoxSizeMode.CenterImage;
                    picOrgBanner.Padding = new Padding(0);
                }

                pnlHeaderTicker = new Panel
                {
                    Location = new Point(10, 44),
                    Size = new Size(Math.Max(200, hdrW - 210), 24),
                    Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right,
                    BackColor = Color.Transparent
                };
                typeof(Panel).InvokeMember("DoubleBuffered",
                    System.Reflection.BindingFlags.SetProperty | System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic,
                    null, pnlHeaderTicker, new object[] { true });
                pnlHeaderTicker.Paint += (s, pe) =>
                {
                    if (activeTickerImg == null) return;
                    int tw = activeTickerImg.Width;
                    if (tw <= 0) return;
                    int x = -(tickerOffsetPx % tw);
                    while (x < pnlHeaderTicker.Width)
                    {
                        pe.Graphics.DrawImage(activeTickerImg, x, 0, tw, activeTickerImg.Height);
                        x += tw;
                    }
                };
                panelOrgHeader.Controls.Add(pnlHeaderTicker);
                pnlHeaderTicker.BringToFront();

                tickerTimer = new System.Windows.Forms.Timer { Interval = 35 };
                tickerTimer.Tick += (s, e) =>
                {
                    if (activeTickerImg != null && pnlHeaderTicker != null && !pnlHeaderTicker.IsDisposed)
                    {
                        tickerOffsetPx = (tickerOffsetPx + 2) % Math.Max(1, activeTickerImg.Width);
                        pnlHeaderTicker.Invalidate();
                    }
                };
                tickerTimer.Start();
                if (pictureBox3 != null)
                {
                    this.Controls.Remove(pictureBox3);
                    panelOrgHeader.Controls.Add(pictureBox3);
                    pictureBox3.Anchor = AnchorStyles.Top | AnchorStyles.Right;
                    pictureBox3.Size = new Size(58, 56);
                    pictureBox3.Location = new Point(hdrW - 196, 5);
                    pictureBox3.BackColor = Color.Transparent;
                    pictureBox3.BringToFront();
                }
                if (pictureBox2 != null)
                {
                    this.Controls.Remove(pictureBox2);
                    panelOrgHeader.Controls.Add(pictureBox2);
                    pictureBox2.Anchor = AnchorStyles.Top | AnchorStyles.Right;
                    pictureBox2.Size = new Size(54, 56);
                    pictureBox2.Location = new Point(hdrW - 130, 5);
                    pictureBox2.BackColor = Color.Transparent;
                    pictureBox2.BringToFront();
                }
                if (pictureBox1 != null)
                {
                    this.Controls.Remove(pictureBox1);
                    panelOrgHeader.Controls.Add(pictureBox1);
                    pictureBox1.Anchor = AnchorStyles.Top | AnchorStyles.Right;
                    pictureBox1.Size = new Size(58, 56);
                    pictureBox1.Location = new Point(hdrW - 68, 5);
                    pictureBox1.BackColor = Color.Transparent;
                    pictureBox1.BringToFront();
                }
            }

            // Shift CW Decode box (panelCwLive) to top-right between header and frequency adjust
            if (panelCwLive != null)
            {
                if (tabPage1 != null && tabPage1.Controls.Contains(panelCwLive))
                {
                    tabPage1.Controls.Remove(panelCwLive);
                }
                this.Controls.Add(panelCwLive);
                panelCwLive.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;
                panelCwLive.Location = new Point(458, 82);
                panelCwLive.Size = new Size(Math.Max(316, this.ClientSize.Width - 470), 84);
                panelCwLive.BringToFront();

                if (lblCwMainTitle != null) lblCwMainTitle.Location = new Point(8, 5);
                if (lblCwMainState != null)
                {
                    lblCwMainState.Location = new Point(192, 4);
                    lblCwMainState.Size = new Size(70, 16);
                }
                if (lblCwMainRssi != null) lblCwMainRssi.Location = new Point(8, 23);
                if (lblCwMainLiveHdr != null) lblCwMainLiveHdr.Location = new Point(8, 43);
                if (lblCwMainLive != null)
                {
                    lblCwMainLive.Location = new Point(50, 41);
                    lblCwMainLive.Width = Math.Max(180, panelCwLive.Width - 210);
                }
                if (lblCwMainLastHdr != null) lblCwMainLastHdr.Location = new Point(8, 63);
                if (lblCwMainLast != null)
                {
                    lblCwMainLast.Location = new Point(50, 61);
                    lblCwMainLast.Width = Math.Max(180, panelCwLive.Width - 210);
                }

                if (RxDataTextBox != null) { RxDataTextBox.Top += 6; RxDataTextBox.Height += 58; }
                if (panelPongBox != null) { panelPongBox.Top += 6; panelPongBox.Height += 58; }

                int sndRightX = Math.Max(270, panelCwLive.Width - 150);

                btnCwSoundToggle = new Button
                {
                    Text = "Sound: ON",
                    Font = new Font("MS Gothic", 8F, FontStyle.Bold),
                    Location = new Point(Math.Max(270, panelCwLive.Width - 150), 3),
                    Size = new Size(142, 19),
                    Anchor = AnchorStyles.Top | AnchorStyles.Right,
                    BackColor = Color.FromArgb(21, 128, 61),
                    ForeColor = Color.White,
                    FlatStyle = FlatStyle.Flat,
                    UseVisualStyleBackColor = false
                };
                btnCwSoundToggle.FlatAppearance.BorderSize = 0;
                btnCwSoundToggle.Click += (s, e) =>
                {
                    cwSoundEnabled = !cwSoundEnabled;
                    btnCwSoundToggle.Text = cwSoundEnabled ? "Sound: ON" : "Sound: OFF";
                    btnCwSoundToggle.BackColor = cwSoundEnabled
                        ? Color.FromArgb(21, 128, 61)
                        : Color.FromArgb(71, 85, 105);
                    if (!cwSoundEnabled)
                    {
                        string dump;
                        while (cwSoundQueue.TryDequeue(out dump)) { }
                    }
                };
                panelCwLive.Controls.Add(btnCwSoundToggle);
                btnCwSoundToggle.BringToFront();

                cmbSoundProfile = new ComboBox
                {
                    DropDownStyle = ComboBoxStyle.DropDownList,
                    Font = new Font("Microsoft Sans Serif", 7.8F, FontStyle.Bold),
                    Location = new Point(sndRightX, 23),
                    Size = new Size(142, 19),
                    Anchor = AnchorStyles.Top | AnchorStyles.Right,
                    BackColor = Color.FromArgb(30, 41, 59),
                    ForeColor = Color.White,
                    FlatStyle = FlatStyle.Flat
                };
                cmbSoundProfile.Items.AddRange(new object[]
                {
                    "Morse + Chime",
                    "Soft Beep (600Hz)",
                    "High Ping (900Hz)",
                    "Radio Bell",
                    "CW Only",
                    "GMSK Only"
                });
                cmbSoundProfile.SelectedIndex = 0;
                cmbSoundProfile.SelectedIndexChanged += (s, e) =>
                {
                    selectedSoundProfile = cmbSoundProfile.SelectedIndex;
                    if (!cwSoundEnabled) return;
                    if (selectedSoundProfile == 4) EnqueueCwMorseSound("E");
                    else EnqueueGmskPacketSound(true);
                };
                panelCwLive.Controls.Add(cmbSoundProfile);
                cmbSoundProfile.BringToFront();

                cmbAckSound = new ComboBox
                {
                    DropDownStyle = ComboBoxStyle.DropDownList,
                    Font = new Font("Microsoft Sans Serif", 7.8F, FontStyle.Bold),
                    Location = new Point(sndRightX, 43),
                    Size = new Size(142, 19),
                    Anchor = AnchorStyles.Top | AnchorStyles.Right,
                    BackColor = Color.FromArgb(20, 83, 45),
                    ForeColor = Color.White,
                    FlatStyle = FlatStyle.Flat
                };
                cmbAckSound.Items.AddRange(new object[]
                {
                    "ACK: Up Chime",
                    "ACK: Double Ding",
                    "ACK: High Beep",
                    "ACK: Soft Tone",
                    "ACK: Silent"
                });
                cmbAckSound.SelectedIndex = 0;
                cmbAckSound.SelectedIndexChanged += (s, e) =>
                {
                    selectedAckSound = cmbAckSound.SelectedIndex;
                    EnqueueAckSound(true);
                };
                panelCwLive.Controls.Add(cmbAckSound);
                cmbAckSound.BringToFront();

                cmbNackSound = new ComboBox
                {
                    DropDownStyle = ComboBoxStyle.DropDownList,
                    Font = new Font("Microsoft Sans Serif", 7.8F, FontStyle.Bold),
                    Location = new Point(sndRightX, 63),
                    Size = new Size(142, 19),
                    Anchor = AnchorStyles.Top | AnchorStyles.Right,
                    BackColor = Color.FromArgb(127, 29, 29),
                    ForeColor = Color.White,
                    FlatStyle = FlatStyle.Flat
                };
                cmbNackSound.Items.AddRange(new object[]
                {
                    "NACK: Down Alert",
                    "NACK: Low Buzz",
                    "NACK: Triple Beep",
                    "NACK: Sharp Drop",
                    "NACK: Silent"
                });
                cmbNackSound.SelectedIndex = 0;
                cmbNackSound.SelectedIndexChanged += (s, e) =>
                {
                    selectedNackSound = cmbNackSound.SelectedIndex;
                    EnqueueNackSound(true);
                };
                panelCwLive.Controls.Add(cmbNackSound);
                cmbNackSound.BringToFront();
            }

            if (tabPage1 != null && Command_HEX != null && cmbQuickCommand == null)
            {
                quickCommandEntries = commandList.GetAllCommands();
                cmbQuickCommand = new ComboBox
                {
                    Name = "cmbQuickCommand",
                    DropDownStyle = ComboBoxStyle.DropDownList,
                    Font = new Font("Microsoft Sans Serif", 9.5F, FontStyle.Bold),
                    Location = new Point(Command_HEX.Right + 10, Command_HEX.Top),
                    Size = new Size(Math.Max(180, tabPage1.ClientSize.Width - Command_HEX.Right - 18), Command_HEX.Height),
                    Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right,
                    DropDownWidth = 460
                };
                cmbQuickCommand.Items.Add("-- Select Command (OBC / FM-1 / FM-2) --");
                foreach (var entry in quickCommandEntries)
                {
                    cmbQuickCommand.Items.Add($"[{entry.Item3}] {entry.Item2} ({entry.Item1})");
                }
                cmbQuickCommand.SelectedIndex = 0;
                cmbQuickCommand.SelectedIndexChanged += (s, e) =>
                {
                    if (syncingCmdFields || cmbQuickCommand.SelectedIndex <= 0) return;
                    int idx = cmbQuickCommand.SelectedIndex - 1;
                    if (idx < 0 || idx >= quickCommandEntries.Count) return;
                    var entry = quickCommandEntries[idx];
                    Command_HEX.Text = entry.Item1;
                    if (Comments != null) Comments.Text = entry.Item2;
                };
                tabPage1.Controls.Add(cmbQuickCommand);
                cmbQuickCommand.BringToFront();
            }

            if (RadioMode != null && rbDummyMode == null)
            {
                if (FmdRadioButton != null) FmdRadioButton.Location = new Point(10, 18);
                int col2X = (FmdRadioButton != null) ? Math.Max(104, FmdRadioButton.Right + 10) : 104;
                if (CwRadioButton != null)
                {
                    CwRadioButton.Location = new Point(col2X, 18);
                    CwRadioButton.BringToFront();
                    int needW = CwRadioButton.Right + 10;
                    if (needW > RadioMode.Width)
                    {
                        int delta = needW - RadioMode.Width;
                        RadioMode.Left -= delta;
                        RadioMode.Width = needW;
                    }
                }
                rbDummyMode = new RadioButton
                {
                    AutoSize = true,
                    Name = "rbDummyMode",
                    Text = "Dummy",
                    Location = new Point(10, 44),
                    UseVisualStyleBackColor = true
                };
                rbDummyMode.CheckedChanged += (s, e) =>
                {
                    if (rbDummyMode != null && rbDummyMode.Checked)
                    {
                        if (digipeaterWindow != null && !digipeaterWindow.IsDisposed)
                        {
                            digipeaterWindow.Close();
                        }
                        TELEMETRY_FLAG = true;
                        DIGIPEATER_FLAG = false;
                        SetCommandInputDummyMode(true);
                        if (TransmitButton != null) TransmitButton.Enabled = true;
                        if (Comments != null) Comments.Text = "Dummy Mode: Type text/data and press Transmit";
                    }
                };
                RadioMode.Controls.Add(rbDummyMode);
                rbDummyMode.BringToFront();

                rbMorseMode = new RadioButton
                {
                    AutoSize = true,
                    Name = "rbMorseMode",
                    Text = "Morse",
                    Location = new Point(col2X, 44),
                    UseVisualStyleBackColor = true
                };
                rbMorseMode.CheckedChanged += (s, e) =>
                {
                    if (rbMorseMode != null && rbMorseMode.Checked)
                    {
                        if (digipeaterWindow != null && !digipeaterWindow.IsDisposed)
                        {
                            digipeaterWindow.Close();
                        }
                        TELEMETRY_FLAG = true;
                        DIGIPEATER_FLAG = false;
                        SetCommandInputDummyMode(true, true);
                        if (TransmitButton != null) TransmitButton.Enabled = true;
                        if (Comments != null) Comments.Text = "Morse Mode: Type text and press Transmit to send in Morse code";
                    }
                };
                RadioMode.Controls.Add(rbMorseMode);
                rbMorseMode.BringToFront();
            }

            if (tabPage1 != null && chkAutoSaveExcel != null && lblCurrentPktStats == null)
            {
                lblCurrentPktStats = new Label
                {
                    AutoSize = true,
                    Name = "lblCurrentPktStats",
                    Text = "Cur RX: 0/0 | Cur Lost: 0",
                    Font = new Font("MS UI Gothic", 11.5F, FontStyle.Bold),
                    Location = new Point(chkAutoSaveExcel.Right + 16, chkAutoSaveExcel.Top),
                    Anchor = AnchorStyles.Bottom | AnchorStyles.Left,
                    BackColor = Color.Transparent
                };
                tabPage1.Controls.Add(lblCurrentPktStats);
                lblCurrentPktStats.BringToFront();
            }

            this.Controls.Add(lblUlFreqTitle);
            this.Controls.Add(txtUlFreqMHz);
            this.Controls.Add(lblDlFreqTitle);
            this.Controls.Add(txtDlFreqMHz);
            this.Controls.Add(btnApplyFreq);
            this.Controls.Add(btnThemeToggle);
            lblUlFreqTitle.BringToFront();
            txtUlFreqMHz.BringToFront();
            lblDlFreqTitle.BringToFront();
            txtDlFreqMHz.BringToFront();
            btnApplyFreq.BringToFront();
            btnThemeToggle.BringToFront();

            ApplyTheme(false);
            LayoutResponsiveControls();
        }

        private void ApplyManualFrequencies()
        {
            if (txtUlFreqMHz == null || txtDlFreqMHz == null) return;

            if (!double.TryParse(txtUlFreqMHz.Text.Trim(), NumberStyles.Float, CultureInfo.InvariantCulture, out double ulVal) || ulVal <= 0)
            {
                MessageBox.Show("Invalid Uplink frequency. Enter MHz (e.g. 435.313000) or Hz.", "Invalid Uplink Frequency", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }
            if (!double.TryParse(txtDlFreqMHz.Text.Trim(), NumberStyles.Float, CultureInfo.InvariantCulture, out double dlVal) || dlVal <= 0)
            {
                MessageBox.Show("Invalid Downlink frequency. Enter MHz (e.g. 437.375000) or Hz.", "Invalid Downlink Frequency", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }

            double newUlHz = ulVal < 10000.0 ? ulVal * 1e6 : ulVal;
            double newDlHz = dlVal < 10000.0 ? dlVal * 1e6 : dlVal;

            ulFreq = newUlHz;
            dlFreq = newDlHz;
            cwFreq = newDlHz;
            txtUlFreqMHz.Text = (newUlHz / 1e6).ToString("F6", CultureInfo.InvariantCulture);
            txtDlFreqMHz.Text = (newDlHz / 1e6).ToString("F6", CultureInfo.InvariantCulture);

            if (freqLabel != null)
            {
                freqLabel.Text = (newDlHz / 1e6).ToString("F6", CultureInfo.InvariantCulture);
            }
            if (lblCwMainTitle != null)
            {
                lblCwMainTitle.Text = string.Format(CultureInfo.InvariantCulture, "CW DECODE  {0:F3} MHz", newDlHz / 1e6);
            }

            if (plutoSdrConnected && plutoSdrLink != null && plutoSdrLink.IsConnected)
            {
                double txOff = newUlHz - 435313000.0 - freqAddjustValue;
                double rxOff = newDlHz - 437375000.0 + freqAddjustValue;
                plutoSdrLink.SetDopplerOffsets(txOff, rxOff);
            }
            if (RadioPortConnected)
            {
                ChangeFrequency((int)Math.Round(uplinkFlag ? newUlHz : newDlHz));
            }
            if (RxDataTextBox != null && !RxDataTextBox.IsDisposed)
            {
                RxDataTextBox.AppendText(string.Format(CultureInfo.InvariantCulture,
                    "[FREQ] Updated Uplink={0:F6} MHz | Downlink={1:F6} MHz\n", newUlHz / 1e6, newDlHz / 1e6));
            }
        }

        private void ApplyTheme(bool dark)
        {
            isDarkTheme = dark;
            IsDarkThemeActive = dark;
            if (btnThemeToggle != null)
            {
                btnThemeToggle.Text = dark ? "Light Mode" : "Dark Mode";
                btnThemeToggle.BackColor = dark ? Color.FromArgb(226, 232, 240) : Color.FromArgb(30, 41, 59);
                btnThemeToggle.ForeColor = dark ? Color.FromArgb(15, 23, 42) : Color.White;
            }

            try
            {
                Image bg = null;
                if (dark)
                {
                    if (cachedWorldMapDark == null)
                    {
                        string p = FindImageAssetPath("world_map_dark.png");
                        if (p != null) cachedWorldMapDark = Image.FromFile(p);
                    }
                    bg = cachedWorldMapDark;
                }
                else
                {
                    if (cachedWorldMapLight == null)
                    {
                        string p = FindImageAssetPath("world_map_light.png");
                        if (p != null) cachedWorldMapLight = Image.FromFile(p);
                    }
                    bg = cachedWorldMapLight;
                }

                this.BackgroundImage = bg;
                this.BackgroundImageLayout = ImageLayout.Stretch;
                if (tabPage1 != null) { tabPage1.BackgroundImage = bg; tabPage1.BackgroundImageLayout = ImageLayout.Stretch; }
                if (tabPage2 != null) { tabPage2.BackgroundImage = bg; tabPage2.BackgroundImageLayout = ImageLayout.Stretch; }
                if (tabPage3 != null) { tabPage3.BackgroundImage = bg; tabPage3.BackgroundImageLayout = ImageLayout.Stretch; }
            }
            catch { }

            Color formBg = dark ? Color.FromArgb(15, 23, 42) : Color.FromArgb(240, 240, 234);
            Color cardBg = dark ? Color.FromArgb(30, 41, 59) : Color.FromArgb(245, 245, 240);
            Color inputBg = dark ? Color.FromArgb(51, 65, 85) : Color.White;
            Color btnBg = dark ? Color.FromArgb(51, 65, 85) : SystemColors.Control;
            Color textFg = dark ? Color.FromArgb(241, 245, 249) : Color.Black;

            this.BackColor = formBg;
            this.ForeColor = textFg;
            if (panelOrgHeader != null)
            {
                panelOrgHeader.BackColor = dark ? Color.FromArgb(15, 23, 42) : Color.FromArgb(245, 245, 243);
            }
            if (panelOrgAccent != null)
            {
                panelOrgAccent.BackColor = Color.FromArgb(153, 27, 27);
            }
            if (picOrgBanner != null)
            {
                try
                {
                    string bp = FindImageAssetPath(dark ? "apn_banner_dark.png" : "apn_banner_light.png");
                    if (bp != null) picOrgBanner.Image = Image.FromFile(bp);
                }
                catch { }
            }
            try
            {
                if (dark)
                {
                    if (cachedTickerDark == null)
                    {
                        string tp = FindImageAssetPath("apn_ticker_dark.png");
                        if (tp != null) cachedTickerDark = Image.FromFile(tp);
                    }
                    activeTickerImg = cachedTickerDark;
                }
                else
                {
                    if (cachedTickerLight == null)
                    {
                        string tp = FindImageAssetPath("apn_ticker_light.png");
                        if (tp != null) cachedTickerLight = Image.FromFile(tp);
                    }
                    activeTickerImg = cachedTickerLight;
                }
                if (pnlHeaderTicker != null) pnlHeaderTicker.Invalidate();
            }
            catch { }
            ApplyThemeToControls(this.Controls, dark, cardBg, inputBg, btnBg, textFg);
            StyleActionButtons();
            foreach (Form f in Application.OpenForms)
            {
                if (f != this && (f.GetType().Name.StartsWith("inputDialog", StringComparison.Ordinal) || f is sendDialogDigipeaterCMD || f is commandList))
                {
                    ApplyDecoderDialogTheme(f, dark);
                }
            }
        }

        private static readonly Dictionary<char, string> MorseAudioTable = new Dictionary<char, string>
        {
            {'A', ".-"},   {'B', "-..."}, {'C', "-.-."}, {'D', "-.."},  {'E', "."},
            {'F', "..-."}, {'G', "--."},  {'H', "...."}, {'I', ".."},   {'J', ".---"},
            {'K', "-.-"},  {'L', ".-.."}, {'M', "--"},   {'N', "-."},   {'O', "---"},
            {'P', ".--."}, {'Q', "--.-"}, {'R', ".-."},  {'S', "..."},  {'T', "-"},
            {'U', "..-"},  {'V', "...-"}, {'W', ".--"},  {'X', "-..-"}, {'Y', "-.--"},
            {'Z', "--.."},
            {'0', "-----"},{'1', ".----"},{'2', "..---"},{'3', "...--"},{'4', "....-"},
            {'5', "....."},{'6', "-...."},{'7', "--..."},{'8', "---.."},{'9', "----."},
            {'.', ".-.-.-"},{'-', "-....-"},{'/', "-..-."},{':', "---..."}
        };

        private const string GmskSoundToken = "__GMSK__";
        private const string AckSoundToken = "__ACK__";
        private const string NackSoundToken = "__NACK__";

        private void RecordAckReceived()
        {
            DateTime now = DateTime.UtcNow;
            if ((now - lastAckCountUtc).TotalMilliseconds < 600.0) return;
            lastAckCountUtc = now;
            Interlocked.Increment(ref ackReceivedCount);
            EnqueueAckSound();
            MarkExcelDirtyAndRefreshCounter();
        }

        private void RecordNackReceived()
        {
            DateTime now = DateTime.UtcNow;
            if ((now - lastNackCountUtc).TotalMilliseconds < 600.0) return;
            lastNackCountUtc = now;
            Interlocked.Increment(ref nackReceivedCount);
            EnqueueNackSound();
            MarkExcelDirtyAndRefreshCounter();
        }

        private static string ConvertTextToMorse(string text)
        {
            if (string.IsNullOrWhiteSpace(text)) return "";
            var tokens = new List<string>();
            foreach (char raw in text.ToUpperInvariant())
            {
                if (raw == ' ')
                {
                    if (tokens.Count > 0 && tokens[tokens.Count - 1] != "/") tokens.Add("/");
                }
                else if (MorseAudioTable.TryGetValue(raw, out string code))
                {
                    tokens.Add(code);
                }
            }
            return string.Join(" ", tokens);
        }

        private void EnsureSoundWorkerStarted()
        {
            if (cwSoundThread == null)
            {
                cwSoundThread = new Thread(PlayMorseWorker) { IsBackground = true };
                cwSoundThread.Start();
            }
        }

        private void EnqueueCwMorseSound(string text)
        {
            if (!cwSoundEnabled || selectedSoundProfile == 5 || string.IsNullOrEmpty(text)) return;
            EnsureSoundWorkerStarted();
            if (cwSoundQueue.Count < 64)
            {
                cwSoundQueue.Enqueue(text);
                cwSoundSignal.Set();
            }
        }

        private void EnqueueGmskPacketSound(bool forcePreview = false)
        {
            if (!cwSoundEnabled || selectedSoundProfile == 4) return;
            DateTime now = DateTime.UtcNow;
            if (!forcePreview && (now - lastGmskSoundUtc).TotalMilliseconds < 150) return;
            lastGmskSoundUtc = now;
            EnsureSoundWorkerStarted();
            if (cwSoundQueue.Count < 64)
            {
                cwSoundQueue.Enqueue(GmskSoundToken);
                cwSoundSignal.Set();
            }
        }

        private void EnqueueAckSound(bool forcePreview = false)
        {
            if (!cwSoundEnabled || selectedSoundProfile == 4 || selectedAckSound == 4) return;
            DateTime now = DateTime.UtcNow;
            if (!forcePreview && (now - lastAckSoundUtc).TotalMilliseconds < 150) return;
            lastAckSoundUtc = now;
            EnsureSoundWorkerStarted();
            if (cwSoundQueue.Count < 64)
            {
                cwSoundQueue.Enqueue(AckSoundToken);
                cwSoundSignal.Set();
            }
        }

        private void EnqueueNackSound(bool forcePreview = false)
        {
            if (!cwSoundEnabled || selectedSoundProfile == 4 || selectedNackSound == 4) return;
            DateTime now = DateTime.UtcNow;
            if (!forcePreview && (now - lastNackSoundUtc).TotalMilliseconds < 150) return;
            lastNackSoundUtc = now;
            EnsureSoundWorkerStarted();
            if (cwSoundQueue.Count < 64)
            {
                cwSoundQueue.Enqueue(NackSoundToken);
                cwSoundSignal.Set();
            }
        }

        private void PlayMorseWorker()
        {
            while (true)
            {
                cwSoundSignal.WaitOne();
                while (cwSoundEnabled && cwSoundQueue.TryDequeue(out string item))
                {
                    try
                    {
                        int profile = selectedSoundProfile;
                        byte[] wav;
                        if (item == AckSoundToken) wav = BuildAckWavBytes(selectedAckSound);
                        else if (item == NackSoundToken) wav = BuildNackWavBytes(selectedNackSound);
                        else if (item == GmskSoundToken) wav = BuildGmskWavBytes(profile);
                        else wav = BuildMorseWavBytes(item, profile);
                        if (wav != null && wav.Length > 44)
                        {
                            PlayWavBytes(wav);
                        }
                    }
                    catch { }
                }
            }
        }

        private static void AppendToneSamples(List<short> samples, int sampleRate, double hz, int ms, bool decay)
        {
            int count = (sampleRate * ms) / 1000;
            int fade = Math.Min(count / 4, (sampleRate * 6) / 1000);
            for (int i = 0; i < count; i++)
            {
                double env = 1.0;
                if (i < fade) env = (double)i / fade;
                else if (decay) env = Math.Exp(-4.5 * i / count);
                else if (i > count - fade) env = (double)(count - i) / fade;
                double v = Math.Sin(2.0 * Math.PI * hz * i / sampleRate) * env * 13000.0;
                samples.Add((short)v);
            }
        }

        private static void AppendGapSamples(List<short> samples, int sampleRate, int ms)
        {
            int count = (sampleRate * ms) / 1000;
            for (int i = 0; i < count; i++) samples.Add(0);
        }

        private static byte[] BuildAckWavBytes(int ackProfile)
        {
            if (ackProfile == 4) return null;
            const int sampleRate = 22050;
            var samples = new List<short>(8192);
            if (ackProfile == 1) // Double Ding
            {
                AppendToneSamples(samples, sampleRate, 1046.5, 65, true);
                AppendGapSamples(samples, sampleRate, 25);
                AppendToneSamples(samples, sampleRate, 1046.5, 110, true);
            }
            else if (ackProfile == 2) // High Beep
            {
                AppendToneSamples(samples, sampleRate, 1400.0, 115, false);
            }
            else if (ackProfile == 3) // Soft Tone
            {
                AppendToneSamples(samples, sampleRate, 660.0, 70, false);
                AppendGapSamples(samples, sampleRate, 15);
                AppendToneSamples(samples, sampleRate, 880.0, 110, true);
            }
            else // Up Chime
            {
                AppendToneSamples(samples, sampleRate, 880.0, 65, false);
                AppendGapSamples(samples, sampleRate, 15);
                AppendToneSamples(samples, sampleRate, 1318.51, 120, true);
            }
            return SamplesToWavBytes(samples, sampleRate);
        }

        private static byte[] BuildNackWavBytes(int nackProfile)
        {
            if (nackProfile == 4) return null;
            const int sampleRate = 22050;
            var samples = new List<short>(8192);
            if (nackProfile == 1) // Low Buzz
            {
                AppendToneSamples(samples, sampleRate, 220.0, 95, false);
                AppendGapSamples(samples, sampleRate, 40);
                AppendToneSamples(samples, sampleRate, 220.0, 130, false);
            }
            else if (nackProfile == 2) // Triple Beep
            {
                AppendToneSamples(samples, sampleRate, 440.0, 55, false);
                AppendGapSamples(samples, sampleRate, 30);
                AppendToneSamples(samples, sampleRate, 440.0, 55, false);
                AppendGapSamples(samples, sampleRate, 30);
                AppendToneSamples(samples, sampleRate, 440.0, 85, true);
            }
            else if (nackProfile == 3) // Sharp Drop
            {
                AppendToneSamples(samples, sampleRate, 600.0, 75, false);
                AppendGapSamples(samples, sampleRate, 20);
                AppendToneSamples(samples, sampleRate, 300.0, 160, true);
            }
            else // Down Alert
            {
                AppendToneSamples(samples, sampleRate, 520.0, 95, false);
                AppendGapSamples(samples, sampleRate, 35);
                AppendToneSamples(samples, sampleRate, 340.0, 150, true);
            }
            return SamplesToWavBytes(samples, sampleRate);
        }

        private static byte[] BuildGmskWavBytes(int profile)
        {
            if (profile == 4) return null; // CW Only
            const int sampleRate = 22050;
            var samples = new List<short>(8192);

            if (profile == 1) // Soft Beep (600Hz) -> double beep
            {
                AppendToneSamples(samples, sampleRate, 900.0, 55, false);
                AppendGapSamples(samples, sampleRate, 35);
                AppendToneSamples(samples, sampleRate, 900.0, 65, false);
            }
            else if (profile == 2) // High Ping (900Hz)
            {
                AppendToneSamples(samples, sampleRate, 1320.0, 95, true);
            }
            else if (profile == 3) // Radio Bell
            {
                AppendToneSamples(samples, sampleRate, 1046.5, 160, true);
            }
            else // Morse + Chime / GMSK Only -> pleasant dual chime
            {
                AppendToneSamples(samples, sampleRate, 880.0, 65, false);
                AppendGapSamples(samples, sampleRate, 20);
                AppendToneSamples(samples, sampleRate, 1174.66, 95, true);
            }
            return SamplesToWavBytes(samples, sampleRate);
        }

        private static byte[] BuildMorseWavBytes(string text, int profile)
        {
            if (profile == 5) return null; // GMSK Only
            const int sampleRate = 22050;
            double freqHz = (profile == 1) ? 600.0 : (profile == 2) ? 900.0 : (profile == 3) ? 750.0 : 700.0;
            const int ditMs = 55;
            const int dahMs = 165;
            const int intraGapMs = 55;
            const int charGapMs = 140;
            const int wordGapMs = 260;

            var samples = new List<short>(8192);
            Action<int, bool> appendTone = (ms, on) =>
            {
                int count = (sampleRate * ms) / 1000;
                int fade = Math.Min(count / 4, (sampleRate * 5) / 1000);
                for (int i = 0; i < count; i++)
                {
                    if (!on)
                    {
                        samples.Add(0);
                    }
                    else
                    {
                        double env = 1.0;
                        if (i < fade) env = (double)i / fade;
                        else if (i > count - fade) env = (double)(count - i) / fade;
                        double v = Math.Sin(2.0 * Math.PI * freqHz * i / sampleRate) * env * 12000.0;
                        samples.Add((short)v);
                    }
                }
            };

            string upper = text.ToUpperInvariant();
            for (int ci = 0; ci < upper.Length; ci++)
            {
                char ch = upper[ci];
                if (ch == ' ')
                {
                    appendTone(wordGapMs, false);
                    continue;
                }
                if (!MorseAudioTable.TryGetValue(ch, out string code)) continue;
                for (int si = 0; si < code.Length; si++)
                {
                    appendTone(code[si] == '-' ? dahMs : ditMs, true);
                    if (si < code.Length - 1) appendTone(intraGapMs, false);
                }
                appendTone(charGapMs, false);
            }

            return SamplesToWavBytes(samples, sampleRate);
        }

        private static byte[] SamplesToWavBytes(List<short> samples, int sampleRate)
        {
            if (samples == null || samples.Count == 0) return null;
            int dataBytes = samples.Count * 2;
            using (var ms = new MemoryStream(44 + dataBytes))
            using (var bw = new BinaryWriter(ms))
            {
                bw.Write(Encoding.ASCII.GetBytes("RIFF"));
                bw.Write(36 + dataBytes);
                bw.Write(Encoding.ASCII.GetBytes("WAVEfmt "));
                bw.Write(16);
                bw.Write((short)1);
                bw.Write((short)1);
                bw.Write(sampleRate);
                bw.Write(sampleRate * 2);
                bw.Write((short)2);
                bw.Write((short)16);
                bw.Write(Encoding.ASCII.GetBytes("data"));
                bw.Write(dataBytes);
                foreach (short s in samples) bw.Write(s);
                return ms.ToArray();
            }
        }

        private static void PlayWavBytes(byte[] wav)
        {
            if (Environment.OSVersion.Platform == PlatformID.Unix)
            {
                try
                {
                    var psi = new ProcessStartInfo("aplay", "-q -")
                    {
                        UseShellExecute = false,
                        RedirectStandardInput = true,
                        CreateNoWindow = true
                    };
                    using (var proc = Process.Start(psi))
                    {
                        if (proc != null)
                        {
                            proc.StandardInput.BaseStream.Write(wav, 0, wav.Length);
                            proc.StandardInput.Close();
                            proc.WaitForExit(3000);
                            return;
                        }
                    }
                }
                catch { }
            }
            using (var ms = new MemoryStream(wav))
            using (var sp = new SoundPlayer(ms))
            {
                sp.PlaySync();
            }
        }

        private bool transmitBtnPaintHooked = false;

        private void StyleActionButtons()
        {
            Action<Button, Color> styleBtn = (btn, bg) =>
            {
                if (btn == null) return;
                btn.UseVisualStyleBackColor = false;
                btn.FlatStyle = FlatStyle.Flat;
                btn.FlatAppearance.BorderSize = 1;
                btn.FlatAppearance.BorderColor = Color.FromArgb(148, 163, 184);
                btn.BackColor = bg;
                btn.ForeColor = Color.White;
                btn.Font = new Font(btn.Font.FontFamily, btn.Font.Size, FontStyle.Bold);
            };
            styleBtn(TransmitButton, Color.FromArgb(30, 64, 175));        // Professional Royal Navy
            if (TransmitButton != null && !transmitBtnPaintHooked)
            {
                transmitBtnPaintHooked = true;
                TransmitButton.Paint += (s, pe) =>
                {
                    var btn = s as Button;
                    if (btn == null || btn.Enabled) return;
                    using (var bgBrush = new SolidBrush(btn.BackColor))
                    {
                        pe.Graphics.FillRectangle(bgBrush, btn.ClientRectangle);
                    }
                    using (var borderPen = new Pen(Color.FromArgb(148, 163, 184), 1))
                    {
                        pe.Graphics.DrawRectangle(borderPen, 0, 0, btn.Width - 1, btn.Height - 1);
                    }
                    TextRenderer.DrawText(
                        pe.Graphics,
                        btn.Text,
                        btn.Font,
                        btn.ClientRectangle,
                        Color.White,
                        TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
                };
            }
            styleBtn(btnSaveAllExcel, Color.FromArgb(21, 128, 61));       // Forest Green
            styleBtn(SaveReceiveDataButton, Color.FromArgb(15, 118, 110));// Slate Teal
            styleBtn(btn_clear, Color.FromArgb(71, 85, 105));             // Neutral Cool Slate
        }

        public static void ApplyDecoderDialogTheme(Form form, bool dark)
        {
            if (form == null || form.IsDisposed) return;
            try
            {
                Image bg = null;
                if (dark)
                {
                    if (cachedDecoderBgDark == null)
                    {
                        string p = FindImageAssetPath("decoder_bg_dark.png");
                        if (p != null) cachedDecoderBgDark = Image.FromFile(p);
                    }
                    bg = cachedDecoderBgDark;
                }
                else
                {
                    if (cachedDecoderBgLight == null)
                    {
                        string p = FindImageAssetPath("decoder_bg_light.png");
                        if (p != null) cachedDecoderBgLight = Image.FromFile(p);
                    }
                    bg = cachedDecoderBgLight;
                }
                if (bg != null)
                {
                    form.BackgroundImage = bg;
                    form.BackgroundImageLayout = ImageLayout.Stretch;
                }
                form.BackColor = dark ? Color.FromArgb(15, 23, 42) : Color.FromArgb(241, 245, 249);
                form.ForeColor = dark ? Color.FromArgb(226, 232, 240) : Color.FromArgb(15, 23, 42);
                StyleDecoderChildControls(form.Controls, dark);
            }
            catch { }
        }

        private static void StyleDecoderChildControls(Control.ControlCollection controls, bool dark)
        {
            Color textFg = dark ? Color.FromArgb(226, 232, 240) : Color.FromArgb(15, 23, 42);
            Color rtbBg = dark ? Color.FromArgb(24, 36, 58) : Color.FromArgb(244, 247, 250);
            Color inputBg = dark ? Color.FromArgb(51, 65, 85) : Color.White;
            Color btnBg = dark ? Color.FromArgb(51, 65, 85) : SystemColors.Control;

            foreach (Control c in controls)
            {
                if (c is GroupBox || c is Label || c is CheckBox || c is RadioButton)
                {
                    c.BackColor = Color.Transparent;
                    if (c.ForeColor == SystemColors.ControlText || c.ForeColor == Color.Black ||
                        c.ForeColor == Color.FromArgb(226, 232, 240) || c.ForeColor == Color.FromArgb(15, 23, 42))
                    {
                        c.ForeColor = textFg;
                    }
                }
                else if (c is RichTextBox)
                {
                    c.BackColor = rtbBg;
                    c.ForeColor = textFg;
                }
                else if (c is TextBox || c is MaskedTextBox || c is ComboBox || c is NumericUpDown)
                {
                    c.BackColor = inputBg;
                    c.ForeColor = textFg;
                }
                else if (c is DataGridView)
                {
                    var dgv = (DataGridView)c;
                    dgv.BackgroundColor = rtbBg;
                    dgv.GridColor = dark ? Color.FromArgb(51, 65, 85) : Color.FromArgb(203, 213, 225);
                    dgv.DefaultCellStyle.BackColor = inputBg;
                    dgv.DefaultCellStyle.ForeColor = textFg;
                    dgv.ColumnHeadersDefaultCellStyle.BackColor = dark ? Color.FromArgb(30, 41, 59) : Color.FromArgb(226, 232, 240);
                    dgv.ColumnHeadersDefaultCellStyle.ForeColor = textFg;
                    dgv.EnableHeadersVisualStyles = false;
                }
                else if (c is Button && c.BackColor == SystemColors.Control)
                {
                    c.BackColor = btnBg;
                    c.ForeColor = textFg;
                }

                if (c.HasChildren)
                {
                    StyleDecoderChildControls(c.Controls, dark);
                }
            }
        }

        private void ApplyThemeToControls(Control.ControlCollection controls, bool dark, Color cardBg, Color inputBg, Color btnBg, Color textFg)
        {
            foreach (Control c in controls)
            {
                if (c == panelOrgHeader || c == panelCwLive || c == freqLabel ||
                    c == btnThemeToggle || c == btnApplyFreq || c == btnSendPing ||
                    c == btnCwSoundToggle || c == cmbSoundProfile || c == cmbAckSound || c == cmbNackSound ||
                    c == SaveReceiveDataButton || c == btnSaveAllExcel ||
                    c == btn_clear || c == TransmitButton || c == btnApplyCmdParams ||
                    c == lblPongStatus || c == lblCwMainState)
                {
                    continue;
                }

                if (c.Name == "pnlRsvControls")
                {
                    c.BackColor = Color.Transparent;
                }
                else if (c == panelPongBox)
                {
                    c.BackColor = dark ? Color.FromArgb(30, 44, 70) : Color.FromArgb(236, 242, 248);
                    c.ForeColor = textFg;
                }
                else if (c is TabPage)
                {
                    c.BackColor = dark ? Color.FromArgb(15, 23, 42) : Color.FromArgb(240, 240, 234);
                    c.ForeColor = textFg;
                }
                else if (c is GroupBox || c is RadioButton || c is CheckBox || c is Label)
                {
                    c.BackColor = Color.Transparent;
                    if (c == lblPongCount)
                    {
                        c.ForeColor = dark ? Color.FromArgb(203, 213, 225) : Color.Black;
                    }
                    else if (c == lblRsvHexPreview || c == lblPktHexPreview)
                    {
                        c.ForeColor = dark ? Color.FromArgb(147, 197, 253) : Color.Black;
                    }
                    else if (c != lblCwMainRssi && c != lblCwMainLive && c != lblCwMainLast)
                    {
                        c.ForeColor = textFg;
                    }
                }
                else if (c is TextBox || c is MaskedTextBox || c is ComboBox || c is NumericUpDown)
                {
                    c.BackColor = inputBg;
                    c.ForeColor = textFg;
                }
                else if (c is DataGridView)
                {
                    var dgv = (DataGridView)c;
                    dgv.BackgroundColor = cardBg;
                    dgv.GridColor = dark ? Color.FromArgb(51, 65, 85) : Color.FromArgb(203, 213, 225);
                    dgv.DefaultCellStyle.BackColor = inputBg;
                    dgv.DefaultCellStyle.ForeColor = textFg;
                    dgv.ColumnHeadersDefaultCellStyle.BackColor = dark ? Color.FromArgb(30, 41, 59) : Color.FromArgb(226, 232, 240);
                    dgv.ColumnHeadersDefaultCellStyle.ForeColor = textFg;
                    dgv.EnableHeadersVisualStyles = false;
                }
                else if (c is RichTextBox)
                {
                    if (c == PongRxTextBox)
                    {
                        c.BackColor = dark ? Color.FromArgb(36, 52, 82) : Color.FromArgb(241, 245, 249);
                        c.ForeColor = dark ? Color.FromArgb(167, 243, 208) : Color.Black;
                    }
                    else
                    {
                        c.BackColor = dark ? Color.FromArgb(24, 36, 58) : Color.FromArgb(244, 247, 250);
                        c.ForeColor = dark ? Color.FromArgb(241, 245, 249) : Color.Black;
                    }
                }
                else if (c is Button)
                {
                    c.BackColor = btnBg;
                    c.ForeColor = textFg;
                }

                if (c.HasChildren)
                {
                    ApplyThemeToControls(c.Controls, dark, cardBg, inputBg, btnBg, textFg);
                }
            }
        }

        private static bool TryParseRsvDurationSeconds(string raw, out uint rsvSec)
        {
            rsvSec = 0u;
            string s = (raw ?? "").Trim();
            if (string.IsNullOrEmpty(s))
            {
                return true;
            }
            if (s.StartsWith("0x", StringComparison.OrdinalIgnoreCase))
            {
                return uint.TryParse(s.Substring(2), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out rsvSec);
            }
            char last = char.ToLowerInvariant(s[s.Length - 1]);
            if (last == 'm' || last == 'h' || last == 's')
            {
                string numPart = s.Substring(0, s.Length - 1).Trim();
                if (!uint.TryParse(numPart, NumberStyles.Integer, CultureInfo.InvariantCulture, out uint n))
                {
                    return false;
                }
                ulong mult = (last == 'h') ? 3600UL : (last == 'm' ? 60UL : 1UL);
                ulong total = (ulong)n * mult;
                if (total > uint.MaxValue) return false;
                rsvSec = (uint)total;
                return true;
            }
            return uint.TryParse(s, NumberStyles.Integer, CultureInfo.InvariantCulture, out rsvSec);
        }

        private void ApplyReservationTimeToCommand()
        {
            if (syncingCmdFields || txtRsvTime == null) return;
            rsvScheduledActive = false;

            byte[] bytes = ParseCommandHexBytes();
            if (!IsReservationCapableCommand(bytes)) return;

            uint rsvSec = 0u;
            bool valid = false;
            if (chkRsvAfterTime != null && !chkRsvAfterTime.Checked)
            {
                rsvSec = 0u;
                valid = true;
            }
            else
            {
                valid = TryParseRsvDurationSeconds(txtRsvTime.Text, out rsvSec);
            }

            if (!valid)
            {
                txtRsvTime.BackColor = Color.MistyRose;
                return;
            }
            txtRsvTime.BackColor = SystemColors.Window;

            bytes[9]  = (byte)((rsvSec >> 24) & 0xFF);
            bytes[10] = (byte)((rsvSec >> 16) & 0xFF);
            bytes[11] = (byte)((rsvSec >> 8) & 0xFF);
            bytes[12] = (byte)(rsvSec & 0xFF);

            if (rsvSec > 0u)
            {
                lastRsvTimeSec = rsvSec;
            }

            syncingCmdFields = true;
            try
            {
                var sb = new StringBuilder(38);
                for (int i = 0; i < 13; i++)
                {
                    if (i > 0) sb.Append(' ');
                    sb.Append(bytes[i].ToString("X2"));
                }
                Command_HEX.Text = sb.ToString();
                if (lblRsvHexPreview != null)
                {
                    UpdateRsvRealTimeDisplay(bytes, true, rsvSec);
                }
            }
            finally
            {
                syncingCmdFields = false;
            }
        }

        private void Command_HEX_TextChanged(object sender, EventArgs e)
        {
            if (isDummyRadioMode) return;
            SyncQuickEditFieldsFromCommandHex(false);
        }

        private void EnsurePartitionDownloadCommand(uint addr, bool forcePartitionOpcode)
        {
            byte[] bytes = ParseCommandHexBytes() ?? new byte[13];
            uint baseAddr;
            int matchIdx = FindPartitionForAddress(addr, out baseAddr);
            if (matchIdx <= 0) return;

            bool alreadyFlashDl =
                bytes[0] == 0x53 && bytes[1] == 0x01 && bytes[2] == 0x1D &&
                ((bytes[3] == 0xD1 && (bytes[4] == 0xF2 || bytes[4] == 0xF3 || bytes[4] == 0xF4 || bytes[4] == 0xF8)) ||
                 (bytes[3] == 0xD2 && (bytes[4] == 0xF1 || bytes[4] == 0xF5 || bytes[4] == 0xF6 || bytes[4] == 0xF7 || bytes[4] == 0xF8 || bytes[4] == 0xFC)) ||
                 (bytes[3] == 0xD3 && (bytes[4] == 0xF0 || bytes[4] == 0xF1 || bytes[4] == 0xF3 || bytes[4] == 0xF4 || bytes[4] == 0xFA)) ||
                 (bytes[3] == 0xD4 && (bytes[4] == 0xF1 || bytes[4] == 0xF5 || bytes[4] == 0xF6 || bytes[4] == 0xF7 || bytes[4] == 0xF8 || bytes[4] == 0xFC)));
            if (!forcePartitionOpcode && !alreadyFlashDl) return;
            bool keepRawF8 = alreadyFlashDl && bytes[3] == 0xD1 && bytes[4] == 0xF8 && !forcePartitionOpcode;

            if (!alreadyFlashDl || (forcePartitionOpcode && !keepRawF8))
            {
                bytes[0] = 0x53;
                bytes[1] = 0x01;
                bytes[2] = 0x1D;
                switch (baseAddr)
                {
                    case 0x00000000u: bytes[3] = 0xD1; bytes[4] = 0xF2; bytes[5] = 0x00; bytes[6] = 0xF2; break; // HK_1
                    case 0x02000000u: bytes[3] = 0xD1; bytes[4] = 0xF3; bytes[5] = 0x00; bytes[6] = 0x00; break; // HK_2
                    case 0x04000000u: bytes[3] = 0xD2; bytes[4] = 0xF8; bytes[5] = 0x00; bytes[6] = 0x00; break; // ADCS Mode 1
                    case 0x04200000u: bytes[3] = 0xD2; bytes[4] = 0xFC; bytes[5] = 0x00; bytes[6] = 0x00; break; // ADCS Mode 2 (ADCS_MTQ)
                    case 0x04800000u: // CAM_RGB
                        bytes[3] = 0xD2; bytes[4] = 0xF5;
                        if (bytes[5] != 0xCA) { bytes[5] = 0x00; bytes[6] = 0x00; }
                        break;
                    case 0x05600000u: // CAM_NIR
                        bytes[3] = 0xD2; bytes[4] = 0xF6;
                        if (bytes[5] != 0xCA) { bytes[5] = 0x00; bytes[6] = 0x00; }
                        break;
                    case 0x06400000u: bytes[3] = 0xD2; bytes[4] = 0xF1; bytes[5] = 0x00; bytes[6] = 0x00; break; // CAM_LOG
                    case 0x06A00000u: bytes[3] = 0xD2; bytes[4] = 0xF7; bytes[5] = 0x00; bytes[6] = 0x00; break; // EPDM
                    case 0x07A00000u: bytes[3] = 0xD1; bytes[4] = 0xF4; bytes[5] = 0x00; bytes[6] = 0x00; break; // RSV
                    default: bytes[3] = 0xD1; bytes[4] = 0xF8; bytes[5] = 0x00; bytes[6] = 0x00; break; // Seek_Ptr, DP_M, Flags, Size
                }
            }

            bytes[7] = (byte)((addr >> 24) & 0xFF);
            bytes[8] = (byte)((addr >> 16) & 0xFF);
            bytes[9] = (byte)((addr >> 8) & 0xFF);
            bytes[10] = (byte)(addr & 0xFF);

            ushort curPkts = (ushort)((bytes[11] << 8) | bytes[12]);
            if (curPkts == 0)
            {
                curPkts = (ushort)((baseAddr == 0x04800000u || baseAddr == 0x05600000u) ? 69 : 5);
                bytes[11] = (byte)((curPkts >> 8) & 0xFF);
                bytes[12] = (byte)(curPkts & 0xFF);
                if (numPacketCount != null)
                {
                    numPacketCount.Value = curPkts;
                }
                if (lblPktHexPreview != null)
                {
                    lblPktHexPreview.Text = $"{curPkts} [{bytes[11]:X2} {bytes[12]:X2}]";
                }
            }

            WriteCommandHexBytes(bytes);
            if (Comments != null)
            {
                uint skip = (addr >= baseAddr) ? ((addr - baseAddr) / PacketByteStride) : 0u;
                string curComment = Comments.Text ?? "";
                if (forcePartitionOpcode)
                {
                    Comments.Text = $"Download {AddressPresets[matchIdx].Item1} (@ 0x{addr:X8} - Skip {skip}, {curPkts} Pkts)";
                }
                else if (curComment.StartsWith("Download ", StringComparison.OrdinalIgnoreCase))
                {
                    string prefix = Regex.Replace(curComment, @"\s*\(@\s*0x[0-9A-Fa-f]+.*$", "");
                    Comments.Text = $"{prefix.TrimEnd()} (@ 0x{addr:X8} - Skip {skip}, {curPkts} Pkts)";
                }
            }
        }

        private void txtStartAddr_TextChanged(object sender, EventArgs e)
        {
            if (syncingCmdFields || txtStartAddr == null) return;
            if (TryParseHexAddress(txtStartAddr.Text, out uint addr))
            {
                txtStartAddr.BackColor = SystemColors.Window;
                syncingCmdFields = true;
                try
                {
                    string cleanHex = (txtStartAddr.Text ?? "").Trim();
                    if (cleanHex.StartsWith("0x", StringComparison.OrdinalIgnoreCase)) cleanHex = cleanHex.Substring(2);
                    cleanHex = cleanHex.Replace(" ", "").Replace("_", "").Replace("-", "");
                    if (!txtStartAddr.Focused || cleanHex.Length >= 8)
                    {
                        EnsurePartitionDownloadCommand(addr, false);
                        SelectMatchingAddressPresetAndSkip(addr, true);
                    }
                    else
                    {
                        SetCommandAddress(addr);
                    }
                }
                finally
                {
                    syncingCmdFields = false;
                }
            }
            else
            {
                txtStartAddr.BackColor = Color.FromArgb(254, 226, 226);
            }
        }

        private void txtStartAddr_Leave(object sender, EventArgs e)
        {
            if (syncingCmdFields || txtStartAddr == null) return;
            if (TryParseHexAddress(txtStartAddr.Text, out uint addr))
            {
                syncingCmdFields = true;
                try
                {
                    txtStartAddr.Text = addr.ToString("X8");
                    txtStartAddr.BackColor = SystemColors.Window;
                    EnsurePartitionDownloadCommand(addr, false);
                    SelectMatchingAddressPresetAndSkip(addr, true);
                }
                finally
                {
                    syncingCmdFields = false;
                }
            }
        }

        private void cmbAddrPreset_SelectedIndexChanged(object sender, EventArgs e)
        {
            if (syncingCmdFields || cmbAddrPreset == null) return;
            int idx = cmbAddrPreset.SelectedIndex;
            if (idx <= 0 || idx >= AddressPresets.Length) return;

            uint baseAddr = AddressPresets[idx].Item2;
            uint skip = ReadCurrentSkipPackets();
            uint addr = ComputeStartAddressFromSkip(baseAddr, skip);
            syncingCmdFields = true;
            try
            {
                if (txtStartAddr != null)
                {
                    txtStartAddr.Text = addr.ToString("X8");
                    txtStartAddr.BackColor = SystemColors.Window;
                }
                EnsurePartitionDownloadCommand(addr, true);
            }
            finally
            {
                syncingCmdFields = false;
            }
        }

        private void ApplySkipPacketsToAddress(uint skip)
        {
            uint baseAddr = GetActiveBaseAddress();
            uint addr = ComputeStartAddressFromSkip(baseAddr, skip);
            syncingCmdFields = true;
            try
            {
                if (txtStartAddr != null)
                {
                    txtStartAddr.Text = addr.ToString("X8");
                    txtStartAddr.BackColor = SystemColors.Window;
                }
                EnsurePartitionDownloadCommand(addr, false);
            }
            finally
            {
                syncingCmdFields = false;
            }
        }

        private void numSkipPackets_ValueChanged(object sender, EventArgs e)
        {
            if (syncingCmdFields || numSkipPackets == null) return;
            uint skip = (uint)Math.Max(0, (int)numSkipPackets.Value);
            ApplySkipPacketsToAddress(skip);
        }

        private void numSkipPackets_TextChanged(object sender, EventArgs e)
        {
            if (syncingCmdFields || numSkipPackets == null) return;
            string txt = numSkipPackets.Text != null ? numSkipPackets.Text.Trim() : "";
            if (uint.TryParse(txt, NumberStyles.Integer, CultureInfo.InvariantCulture, out uint skip) && skip <= 131071u)
            {
                ApplySkipPacketsToAddress(skip);
            }
        }

        private void ApplyPacketCountToCommand(ushort count)
        {
            syncingCmdFields = true;
            try
            {
                SetCommandPacketNumber(count);
                if (lblPktHexPreview != null)
                {
                    lblPktHexPreview.Text = $"{count} [{(count >> 8) & 0xFF:X2} {count & 0xFF:X2}]";
                }
            }
            finally
            {
                syncingCmdFields = false;
            }
        }

        private void numPacketCount_ValueChanged(object sender, EventArgs e)
        {
            if (syncingCmdFields || numPacketCount == null) return;
            ushort count = (ushort)Math.Min(65535, Math.Max(0, (int)numPacketCount.Value));
            ApplyPacketCountToCommand(count);
        }

        private void numPacketCount_TextChanged(object sender, EventArgs e)
        {
            if (syncingCmdFields || numPacketCount == null) return;
            string txt = numPacketCount.Text != null ? numPacketCount.Text.Trim() : "";
            if (int.TryParse(txt, NumberStyles.Integer, CultureInfo.InvariantCulture, out int val) && val >= 0 && val <= 65535)
            {
                ApplyPacketCountToCommand((ushort)val);
            }
        }

        private void btnApplyCmdParams_Click(object sender, EventArgs e)
        {
            byte[] curBytes = ParseCommandHexBytes();
            if (curBytes != null && IsReservationCapableCommand(curBytes) &&
                chkRsvAfterTime != null && chkRsvAfterTime.Checked)
            {
                ApplyReservationTimeToCommand();
                return;
            }

            bool isFlashDl = curBytes != null && curBytes.Length >= 13 &&
                curBytes[0] == 0x53 && curBytes[1] == 0x01 && curBytes[2] == 0x1D &&
                (curBytes[3] == 0xD1 || curBytes[3] == 0xD2 || curBytes[3] == 0xD3 || curBytes[3] == 0xD4);
            if (!isFlashDl)
            {
                return;
            }

            if (txtStartAddr != null)
            {
                if (!TryParseHexAddress(txtStartAddr.Text, out uint addr))
                {
                    MessageBox.Show(
                        "Invalid Starting Address.\nEnter up to 8 hex digits (e.g. 04000000 or 0x04800000).",
                        "Invalid Hex Address",
                        MessageBoxButtons.OK,
                        MessageBoxIcon.Warning);
                    txtStartAddr.Focus();
                    return;
                }
                syncingCmdFields = true;
                try
                {
                    txtStartAddr.Text = addr.ToString("X8");
                    txtStartAddr.BackColor = SystemColors.Window;
                    if (addr != 0u)
                    {
                        EnsurePartitionDownloadCommand(addr, false);
                    }
                    SelectMatchingAddressPresetAndSkip(addr, true);
                }
                finally
                {
                    syncingCmdFields = false;
                }
            }

            if (numPacketCount != null)
            {
                int val;
                if (!int.TryParse((numPacketCount.Text ?? "").Trim(), NumberStyles.Integer, CultureInfo.InvariantCulture, out val))
                {
                    val = (int)numPacketCount.Value;
                }
                val = Math.Min(65535, Math.Max(0, val));
                syncingCmdFields = true;
                try
                {
                    numPacketCount.Value = val;
                    SetCommandPacketNumber((ushort)val);
                    if (lblPktHexPreview != null)
                    {
                        lblPktHexPreview.Text = $"{val} [{(val >> 8) & 0xFF:X2} {val & 0xFF:X2}]";
                    }
                }
                finally
                {
                    syncingCmdFields = false;
                }
            }
        }

        public void SetCommandPacketNumber(ushort count)
        {
            byte[] bytes = ParseCommandHexBytes();
            if (bytes != null)
            {
                if (bytes[0] == 0x53 && bytes[1] == 0x04 && bytes[2] == 0x1D && bytes[3] == 0xD3 && bytes[4] == 0xF3)
                {
                    int idx = Math.Max(1, Math.Min(255, (int)count));
                    bytes[5] = (byte)idx;
                    for (int i = 6; i < 13; i++) bytes[i] = 0x00;
                }
                else
                {
                    bytes[11] = (byte)((count >> 8) & 0xFF);
                    bytes[12] = (byte)(count & 0xFF);
                }
                WriteCommandHexBytes(bytes);
            }
        }

        public void SetCommandAddress(uint addr)
        {
            byte[] bytes = ParseCommandHexBytes();
            if (bytes != null)
            {
                bytes[7] = (byte)((addr >> 24) & 0xFF);
                bytes[8] = (byte)((addr >> 16) & 0xFF);
                bytes[9] = (byte)((addr >> 8) & 0xFF);
                bytes[10] = (byte)(addr & 0xFF);
                WriteCommandHexBytes(bytes);
            }
        }

        private void btn_refresh_Click(object sender, EventArgs e)
        {
            Console.WriteLine("refersh clicked");

            try
            {

                if (TncPortConnected)
                {
                    if (plutoSdrConnected && plutoSdrLink != null)
                    {
                        plutoSdrLink.Disconnect();
                        plutoSdrLink.Connect();
                        return;
                    }

                    TncPort.Close();
                    TncPortConnected = false;
                    TransmitButton.Enabled = false;
                    TncPortComboBox.Enabled = true;
                    TncBaudComboBox.Enabled = true;
                    TncConnectButton.Text = "Connect";

                    int refreshBaud = 115200;
                    string refreshBaudStr = TncBaudComboBox.SelectedItem != null ? TncBaudComboBox.SelectedItem.ToString() : TncBaudComboBox.Text;
                    if (!int.TryParse(refreshBaudStr, out refreshBaud) || refreshBaud <= 0) refreshBaud = 115200;
                    TncPort.PortName = TncPortComboBox.Text;
                    TncPort.BaudRate = refreshBaud;
                    TncPort.DataBits = 8;
                    TncPort.Parity = Parity.None;
                    TncPort.StopBits = StopBits.One;
                    TncPort.NewLine = "\r\n";
                    TncPort.DtrEnable = true;
                    TncPort.RtsEnable = false;
                    if (refreshBaud != 115200)
                    {
                        TncPort.Handshake = Handshake.RequestToSend;
                    }
                    else
                    {
                        TncPort.Handshake = Handshake.None;
                        System.Diagnostics.Trace.WriteLine("Connect STM32WL55 / ADDNICS TNC @ 115200");
                    }
                    TncPort.Open();
                    try { TncPort.DiscardInBuffer(); } catch { }
                    TncPortConnected = true;
                    TransmitButton.Enabled = true;
                    TncPortComboBox.Enabled = false;
                    TncBaudComboBox.Enabled = false;
                    TncConnectButton.Text = "DisConnect";
                    if (refreshBaud == 115200)
                    {
                        try
                        {
                            TncPort.Write("\r\n");
                            TncPort.Write("PA HP\r\n");
                            TncPort.Write("PWR 22\r\n");
                            TncPort.Write("STATUS\r\n");
                        }
                        catch { }
                    }

                }
                else
                {
                    MessageBox.Show($"COM Port not connected: {TncPortComboBox.Text}\n",
                                   "Referesh Failed.");
                }
            }
            catch (Exception ex)
            {
                MessageBox.Show($"COM Port not connected: {TncPortComboBox.Text}\n",
                                   "Referesh Failed.");
            }
        }

        private void btn_digipeater_parser_Click(object sender, EventArgs e)
        {
            if (inputDialogDigipeater == null || inputDialogDigipeater.IsDisposed)
            {
                inputDialogDigipeater = new inputDialogDigipeater();
                inputDialogDigipeater.Show();
            }
            else
            {
                inputDialogDigipeater.BringToFront();
            }
        }

        private void btn_LOG_Click(object sender, EventArgs e)
        {
            if (inputDialogLOG == null || inputDialogLOG.IsDisposed)
            {
                inputDialogLOG = new inputDialogLOG();
                inputDialogLOG.Show();
            }
            else
            {
                inputDialogLOG.BringToFront();
            }
        }

        private void tabPage1_Click(object sender, EventArgs e)
        {

        }

        private void SatelliteNameComboBoxSub_SelectedIndexChanged(object sender, EventArgs e)
        {
            try
            {
                if (SatelliteNameComboBox.SelectedIndex != SatelliteNameComboBoxSub.SelectedIndex &&
                    SatelliteNameComboBoxSub.SelectedIndex >= 0 &&
                    SatelliteNameComboBoxSub.SelectedIndex < SatelliteNameComboBox.Items.Count)
                {
                    SatelliteNameComboBox.SelectedIndex = SatelliteNameComboBoxSub.SelectedIndex;
                }

                if (string.IsNullOrEmpty(freqPath) || !File.Exists(freqPath) || SatelliteNameComboBoxSub.SelectedItem == null)
                {
                    if (tleList != null && tleList.Count > 0 && selectedTle == null)
                    {
                        selectedTle = tleList[0];
                    }
                    return;
                }

                using (var parser = new TextFieldParser(freqPath))
                {
                    parser.Delimiters = new string[] { "," };
                    while (!parser.EndOfData)
                    {
                        var fields = parser.ReadFields();
                        if (fields != null && fields.Length >= 7 &&
                            fields[0] == SatelliteNameComboBoxSub.SelectedItem.ToString())
                        {
                            noradIdLabel.Text = fields[1];

                            double.TryParse(fields[2], NumberStyles.Any, CultureInfo.InvariantCulture, out cwFreq);
                            double.TryParse(fields[3], NumberStyles.Any, CultureInfo.InvariantCulture, out ulFreq);
                            double.TryParse(fields[4], NumberStyles.Any, CultureInfo.InvariantCulture, out dlFreq);

                            dlFreqLabel.Text = (dlFreq / 1000000).ToString(CultureInfo.InvariantCulture);
                            ulFreqLabel.Text = (ulFreq / 1000000).ToString(CultureInfo.InvariantCulture);
                            remarkLabel.Text = fields[5];
                            folderNameLabel.Text = fields[6];
                            satFolderName = fields[6];

                            if (tleList != null)
                            {
                                foreach (var tle in tleList)
                                {
                                    if (tle.getNoradID() == noradIdLabel.Text)
                                    {
                                        selectedTle = tle;
                                        break;
                                    }
                                }
                            }

                            break;
                        }
                    }
                }
            }
            catch { }
        }

        private void button1_Click(object sender, EventArgs e)  //Freq List Button
        {
            //OpenFileDialogクラスのインスタンスを作成
            OpenFileDialog ofd = new OpenFileDialog();

            //はじめのファイル名を指定する
            //はじめに「ファイル名」で表示される文字列を指定する
            ofd.FileName = "FreqList.csv";
            //[ファイルの種類]に表示される選択肢を指定する
            //指定しないとすべてのファイルが表示される
            ofd.Filter = "TLE file(*.csv)|*.csv|すべてのファイル(*.*)|*.*";
            //タイトルを設定する
            ofd.Title = "Select the frequency list file";
            //ダイアログボックスを閉じる前に現在のディレクトリを復元するようにする
            ofd.RestoreDirectory = true;

            //ダイアログを表示する
            if (ofd.ShowDialog() == DialogResult.OK)
            {
                //OKボタンがクリックされたとき、選択されたファイル名を表示する
                Console.WriteLine(ofd.FileName);
                freqPath = ofd.FileName;
                freqPathTextBox.Text = freqPath;
                Properties.Settings.Default.freqPath = freqPath;
                Properties.Settings.Default.Save();
                setSatelliteComboList();
            }

        }

        private void latitudeTextBox_Enter(object sender, EventArgs e)
        {

        }
    }
}
