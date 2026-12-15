using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using OfficeOpenXml;
using OfficeOpenXml.Style;

namespace OpenBirdsOperation
{
    public class RawAx25FrameRecord
    {
        public int FrameIndex { get; set; }
        public DateTime TimestampUtc { get; set; }
        public double ElapsedSec { get; set; }
        public string SourceLink { get; set; }
        public string DestCall { get; set; }
        public int DestSsid { get; set; }
        public string SrcCall { get; set; }
        public int SrcSsid { get; set; }
        public byte Control { get; set; }
        public byte Pid { get; set; }
        public ushort FcsRx { get; set; }
        public ushort FcsCalc { get; set; }
        public bool CrcOk { get; set; }
        public int? RssiDbm { get; set; }
        public int? SnrDb { get; set; }
        public string FlashSource { get; set; } = "FM-1";
        public string Category { get; set; }
        public string StreamName { get; set; }
        public int? PktNum { get; set; }
        public int? TotalPkts { get; set; }
        public ulong? FlashAddr { get; set; }
        public int SeqGapLost { get; set; }
        public int FullFrameLen { get; set; }
        public int PayloadLen { get; set; }
        public string RawOnAirHex { get; set; }
        public string FullAx25Hex { get; set; }
        public string PayloadHex { get; set; }
        public string PayloadText { get; set; }
        public byte[] PayloadBytes { get; set; }
    }

    public class CwBeaconRecord
    {
        public int Index { get; set; }
        public DateTime TimestampUtc { get; set; }
        public double ElapsedSec { get; set; }
        public double? IntervalSec { get; set; }
        public int? RssiDbm { get; set; }
        public string CwType { get; set; }
        public bool CallsignOk { get; set; }
        public bool CompleteOk { get; set; }
        public double? BatV { get; set; }
        public double? SolV { get; set; }
        public double? AntT { get; set; }
        public double? BatT { get; set; }
        public double? BpbT { get; set; }
        public double? I3V3 { get; set; }
        public double? SolI { get; set; }
        public double? BatI { get; set; }
        public int? Flag1 { get; set; }
        public int? Flag2 { get; set; }
        public string RawText { get; set; }
    }

    public class HkTelemetryRecord
    {
        public int Index { get; set; }
        public DateTime TimestampUtc { get; set; }
        public double ElapsedSec { get; set; }
        public int? RssiDbm { get; set; }
        public string FlashSource { get; set; } = "FM-1";
        public string CallSign { get; set; }
        public string FullAx25Hex { get; set; }
        public HKDecodedPacket Packet { get; set; }
        public uint? ExpectedSeq { get; set; }
        public int LostBefore { get; set; }
        public string LossStatus { get; set; }
    }

    public class CameraChunkRecord
    {
        public int Index { get; set; }
        public DateTime TimestampUtc { get; set; }
        public double ElapsedSec { get; set; }
        public int? RssiDbm { get; set; }
        public string FlashSource { get; set; } = "FM-1";
        public string CallSign { get; set; }
        public string FullAx25Hex { get; set; }
        public int PktNum { get; set; }
        public int TotalPkts { get; set; }
        public uint Offset { get; set; }
        public ulong FlashAddr { get; set; }
        public int DataLen { get; set; }
        public byte Status { get; set; }
        public bool HasSoi { get; set; }
        public bool HasEoi { get; set; }
        public int LostBefore { get; set; }
        public string LossStatus { get; set; }
        public string RawHex { get; set; }
        public byte[] RawBytes { get; set; }
    }

    public class FlashChunkRecord
    {
        public int Index { get; set; }
        public DateTime TimestampUtc { get; set; }
        public double ElapsedSec { get; set; }
        public int? RssiDbm { get; set; }
        public string FlashSource { get; set; } = "FM-1";
        public string CallSign { get; set; }
        public string FullAx25Hex { get; set; }
        public string Mission { get; set; }
        public int PktNum { get; set; }
        public int TotalPkts { get; set; }
        public ulong FlashAddr { get; set; }
        public int DataLen { get; set; }
        public byte Status { get; set; }
        public int LostBefore { get; set; }
        public string LossStatus { get; set; }
        public string RawHex { get; set; }
        public byte[] RawBytes { get; set; }
    }

    public class AdcsSampleRecord
    {
        public int SampleIndex { get; set; }
        public DateTime TimestampUtc { get; set; }
        public double ElapsedSec { get; set; }
        public string FlashSource { get; set; } = "FM-1";
        public ushort Seq { get; set; }
        public int SeqGapLost { get; set; }
        public double GyroX { get; set; }
        public double GyroY { get; set; }
        public double GyroZ { get; set; }
        public double MagX { get; set; }
        public double MagY { get; set; }
        public double MagZ { get; set; }
        public double MagB { get; set; }
        public double Mtq1Ut { get; set; }
        public int Mtq1Duty { get; set; }
        public double Mtq2Ut { get; set; }
        public int Mtq2Duty { get; set; }
        public string RawHex { get; set; }
    }

    public class EpdmSampleRecord
    {
        public int FrameNum { get; set; }
        public DateTime TimestampUtc { get; set; }
        public double ElapsedSec { get; set; }
        public string FlashSource { get; set; } = "FM-1";
        public double S1X { get; set; }
        public double S1Y { get; set; }
        public double S1Z { get; set; }
        public double S1B { get; set; }
        public double S2X { get; set; }
        public double S2Y { get; set; }
        public double S2Z { get; set; }
        public double S2B { get; set; }
        public double S3X { get; set; }
        public double S3Y { get; set; }
        public double S3Z { get; set; }
        public double S3B { get; set; }
        public double S4X { get; set; }
        public double S4Y { get; set; }
        public double S4Z { get; set; }
        public double S4B { get; set; }
        public string RawHex { get; set; }
    }

    public class LinkEventRecord
    {
        public int Index { get; set; }
        public DateTime TimestampUtc { get; set; }
        public double ElapsedSec { get; set; }
        public string EventType { get; set; }
        public int? RssiDbm { get; set; }
        public string Details { get; set; }
    }

    public class MissingPacketEntry
    {
        public string StreamName { get; set; }
        public string PartitionName { get; set; }
        public int TransferNumber { get; set; }
        public int PacketNumber { get; set; }
        public int TotalExpected { get; set; }
        public ulong FlashAddress { get; set; }
        public ulong RelativeOffset { get; set; }
        public uint SkipFromPartitionBase { get; set; }
        public int ContiguousRunLength { get; set; }
        public string Status { get; set; }
    }

    public class PacketLossStats
    {
        public string StreamName { get; set; }
        public int ReceivedTotal { get; set; }
        public int UniqueReceived { get; set; }
        public int Duplicates { get; set; }
        public int ExpectedTotal { get; set; }
        public int MissingCount { get; set; }
        public double LossPercent { get; set; }
        public string MissingList { get; set; }
        public List<MissingPacketEntry> MissingEntries { get; set; } = new List<MissingPacketEntry>();
    }

    public class ExportFolderResult
    {
        public string FolderPath { get; set; }
        public List<string> CreatedFiles { get; set; } = new List<string>();
        public int RawAx25Count { get; set; }
        public int RawAx25CrcFailCount { get; set; }
        public int CwCount { get; set; }
        public int HkCount { get; set; }
        public int CameraChunkCount { get; set; }
        public int AdcsPacketCount { get; set; }
        public int AdcsSampleCount { get; set; }
        public int EpdmPacketCount { get; set; }
        public int EpdmSampleCount { get; set; }
        public int TotalDetectedLoss { get; set; }
    }

    /// <summary>
    /// Centralized telemetry session store, packet-loss analyzer, and multi-file Excel exporter.
    /// Records every received CW beacon, HK telemetry packet, Camera chunk, ADCS/EPDM packet & sample,
    /// and FULL G3RUH/NRZ-I/HDLC/AX.25 decoded frame (CRC-OK and CRC-FAIL), and exports separate
    /// analysis- and graph-ready Excel (.xlsx) workbooks into a single session folder.
    /// </summary>
    public class GsExcelLogger
    {
        private readonly object _sync = new object();
        public DateTime SessionStartUtc { get; private set; } = DateTime.UtcNow;

        private readonly List<RawAx25FrameRecord> _rawAx25 = new List<RawAx25FrameRecord>();
        private readonly List<CwBeaconRecord> _cwBeacons = new List<CwBeaconRecord>();
        private readonly List<string> _cwRawLog = new List<string>();
        private readonly List<HkTelemetryRecord> _hkRecords = new List<HkTelemetryRecord>();
        private readonly List<CameraChunkRecord> _camChunks = new List<CameraChunkRecord>();
        private readonly List<FlashChunkRecord> _adcsPackets = new List<FlashChunkRecord>();
        private readonly List<AdcsSampleRecord> _adcsSamples = new List<AdcsSampleRecord>();
        private readonly List<FlashChunkRecord> _epdmPackets = new List<FlashChunkRecord>();
        private readonly List<EpdmSampleRecord> _epdmSamples = new List<EpdmSampleRecord>();
        private readonly List<FlashChunkRecord> _otherFlashPackets = new List<FlashChunkRecord>();
        private readonly List<LinkEventRecord> _linkEvents = new List<LinkEventRecord>();

        // Incremental binary stream decoders for ADCS & EPDM (separate FM-1 vs FM-2 buffers)
        private readonly Dictionary<string, StringBuilder> _adcsHexStreams = new Dictionary<string, StringBuilder>(StringComparer.OrdinalIgnoreCase);
        private readonly Dictionary<string, bool> _adcsHdrFlags = new Dictionary<string, bool>(StringComparer.OrdinalIgnoreCase);
        private readonly Dictionary<string, ushort?> _lastAdcsSeqs = new Dictionary<string, ushort?>(StringComparer.OrdinalIgnoreCase);

        private readonly Dictionary<string, StringBuilder> _epdmHexStreams = new Dictionary<string, StringBuilder>(StringComparer.OrdinalIgnoreCase);
        private readonly Dictionary<string, bool> _epdmHdrFlags = new Dictionary<string, bool>(StringComparer.OrdinalIgnoreCase);

        // Per-stream packet tracking
        private readonly Dictionary<string, int> _lastStreamPkt = new Dictionary<string, int>(StringComparer.OrdinalIgnoreCase);
        private uint? _lastHkSeq = null;
        private DateTime? _lastCwUtc = null;

        // STM32WL55 UART parser context
        private int? _uartLastRssi = null;
        private int? _uartLastSnr = null;
        private string _uartLastSrc = "9NS2S2";
        private string _uartLastDest = "GROUND";
        private string _uartLastRawHex = "";
        private DateTime _uartLastAx25Utc = DateTime.MinValue;
        private bool _inRaw7eBlock = false;
        private readonly StringBuilder _raw7eHexAccum = new StringBuilder();
        private FlashChunkRecord _pendingUartFlash = null;
        private int? _lastCwRssi = null;
        private string _lastCwText = "";
        private DateTime _lastCwTextUtc = DateTime.MinValue;

        // Dedup window when PlutoSdrLink fires both structured OnAx25FrameDecoded and text log
        private bool _plutoDirectMode = false;

        // Active flash partition & source ("FM-1" vs "FM-2")
        private ulong _activeCameraPartitionBase = 0x04800000UL;
        private string _activeFlashSource = "FM-1";
        private string _activeDownloadMission = "";

        public void SetPlutoDirectMode(bool enabled)
        {
            lock (_sync)
            {
                _plutoDirectMode = enabled;
            }
        }

        public void NotifyDownloadCommand(uint startAddr, ushort pktCount, bool isFm2 = false, string missionHint = "")
        {
            lock (_sync)
            {
                _activeFlashSource = isFm2 ? "FM-2" : "FM-1";
                _activeDownloadMission = missionHint ?? "";
                if (startAddr >= 0x04800000u && startAddr < 0x05600000u)
                {
                    _activeCameraPartitionBase = 0x04800000UL;
                }
                else if (startAddr >= 0x05600000u && startAddr < 0x06400000u)
                {
                    _activeCameraPartitionBase = 0x05600000UL;
                }
            }
        }

        public ulong ActiveCameraPartitionBase
        {
            get { lock (_sync) { return _activeCameraPartitionBase; } }
        }

        public static ulong ResolvePartitionBase(ulong addr, out string partName)
        {
            if (addr < 0x02000000UL) { partName = "HK_1"; return 0x00000000UL; }
            if (addr < 0x04000000UL) { partName = "HK_2"; return 0x02000000UL; }
            if (addr < 0x04200000UL) { partName = "ADCS"; return 0x04000000UL; }
            if (addr < 0x04800000UL) { partName = "ADCS_MTQ"; return 0x04200000UL; }
            if (addr < 0x05600000UL) { partName = "CAM_RGB"; return 0x04800000UL; }
            if (addr < 0x06400000UL) { partName = "CAM_NIR"; return 0x05600000UL; }
            if (addr < 0x06800000UL) { partName = "CAM_LOG"; return 0x06400000UL; }
            if (addr < 0x06A00000UL) { partName = "Seek"; return 0x06800000UL; }
            if (addr < 0x07200000UL) { partName = "EPDM"; return 0x06A00000UL; }
            if (addr < 0x07A00000UL) { partName = "DP_M"; return 0x07200000UL; }
            if (addr < 0x07C00000UL) { partName = "RSV"; return 0x07A00000UL; }
            if (addr < 0x07E00000UL) { partName = "Flags"; return 0x07C00000UL; }
            if (addr < 0x08000000UL) { partName = "Size"; return 0x07E00000UL; }
            partName = "FLASH";
            return 0x00000000UL;
        }

        public static ulong ResolveCameraFlashAddress(uint offset, ulong cameraPartitionBase)
        {
            if (offset >= 0x04800000u && offset < 0x06400000u)
            {
                return offset;
            }
            ulong partBase = (cameraPartitionBase == 0x05600000UL) ? 0x05600000UL : 0x04800000UL;
            return partBase + offset;
        }

        public void ResetSession()
        {
            lock (_sync)
            {
                SessionStartUtc = DateTime.UtcNow;
                _rawAx25.Clear();
                _cwBeacons.Clear();
                _cwRawLog.Clear();
                _hkRecords.Clear();
                _camChunks.Clear();
                _adcsPackets.Clear();
                _adcsSamples.Clear();
                _epdmPackets.Clear();
                _epdmSamples.Clear();
                _otherFlashPackets.Clear();
                _linkEvents.Clear();
                _adcsHexStreams.Clear();
                _adcsHdrFlags.Clear();
                _lastAdcsSeqs.Clear();
                _epdmHexStreams.Clear();
                _epdmHdrFlags.Clear();
                _lastStreamPkt.Clear();
                _lastHkSeq = null;
                _lastCwUtc = null;
                _uartLastRssi = null;
                _uartLastSnr = null;
                _uartLastRawHex = "";
                _uartLastAx25Utc = DateTime.MinValue;
                _inRaw7eBlock = false;
                _raw7eHexAccum.Clear();
                _pendingUartFlash = null;
                _lastCwRssi = null;
                _lastCwText = "";
                _lastCwTextUtc = DateTime.MinValue;
                _activeFlashSource = "FM-1";
            }
        }

        public void GetCounts(out int ax25Ok, out int ax25Fail, out int cwCount, out int hkCount, out int camCount, out int adcsPkts, out int epdmPkts, out int lostTotal)
        {
            lock (_sync)
            {
                ax25Ok = _rawAx25.Count(r => r.CrcOk);
                ax25Fail = _rawAx25.Count(r => !r.CrcOk);
                cwCount = _cwBeacons.Count;
                hkCount = _hkRecords.Count;
                camCount = _camChunks.Count;
                adcsPkts = _adcsPackets.Count;
                epdmPkts = _epdmPackets.Count;
                lostTotal = ComputeTotalLossLocked();
            }
        }

        public bool HasAnyData()
        {
            lock (_sync)
            {
                return _rawAx25.Count > 0 || _cwBeacons.Count > 0 || _hkRecords.Count > 0 ||
                       _camChunks.Count > 0 || _adcsPackets.Count > 0 || _adcsSamples.Count > 0 ||
                       _epdmPackets.Count > 0 || _epdmSamples.Count > 0 || _otherFlashPackets.Count > 0 ||
                       _linkEvents.Count > 0;
            }
        }

        public void RecordLinkEvent(string eventType, string details, int? rssiDbm = null)
        {
            lock (_sync)
            {
                DateTime now = DateTime.UtcNow;
                _linkEvents.Add(new LinkEventRecord
                {
                    Index = _linkEvents.Count + 1,
                    TimestampUtc = now,
                    ElapsedSec = Math.Round((now - SessionStartUtc).TotalSeconds, 3),
                    EventType = eventType ?? "EVENT",
                    RssiDbm = rssiDbm,
                    Details = details ?? ""
                });
            }
        }

        /// <summary>
        /// Record a complete G3RUH/NRZ-I/HDLC/AX.25 decoded frame directly from PlutoSdrLink
        /// (both CRC-OK and CRC-FAIL frames are captured for full packet-loss diagnostics).
        /// </summary>
        public void RecordPlutoAx25Frame(RawAx25FrameRecord rec)
        {
            if (rec == null) return;
            lock (_sync)
            {
                DateTime now = rec.TimestampUtc == default(DateTime) ? DateTime.UtcNow : rec.TimestampUtc;
                rec.TimestampUtc = now;
                rec.ElapsedSec = Math.Round((now - SessionStartUtc).TotalSeconds, 3);
                rec.FrameIndex = _rawAx25.Count + 1;

                if (!rec.CrcOk)
                {
                    rec.Category = "CRC_ERROR";
                    rec.StreamName = "CRC_ERROR";
                    _rawAx25.Add(rec);
                    _linkEvents.Add(new LinkEventRecord
                    {
                        Index = _linkEvents.Count + 1,
                        TimestampUtc = now,
                        ElapsedSec = rec.ElapsedSec,
                        EventType = "CRC_FAIL",
                        RssiDbm = rec.RssiDbm,
                        Details = $"AX.25 CRC mismatch len={rec.FullFrameLen}B rx=0x{rec.FcsRx:X4} calc=0x{rec.FcsCalc:X4}"
                    });
                    return;
                }

                ClassifyAndDispatchPayloadLocked(rec);
                _rawAx25.Add(rec);
            }
        }

        private void ClassifyAndDispatchPayloadLocked(RawAx25FrameRecord rec)
        {
            byte[] pl = rec.PayloadBytes ?? new byte[0];
            int plen = pl.Length;
            rec.PayloadLen = plen;
            if (string.IsNullOrEmpty(rec.PayloadHex) && plen > 0)
            {
                rec.PayloadHex = BytesToSpacedHex(pl, 0, plen);
            }

            string callSign = string.IsNullOrWhiteSpace(rec.SrcCall)
                ? "9NS2S2"
                : $"{rec.SrcCall}-{rec.SrcSsid} -> {(string.IsNullOrWhiteSpace(rec.DestCall) ? "GROUND" : rec.DestCall)}-{rec.DestSsid}";

            if (plen >= 3 && pl[0] == 0xAC)
            {
                rec.FlashSource = "LIVE";
                string status = pl[1] == 0x01 ? "ACK COMPLETED (0xAC 0x01)" : "ACK ACCEPTED (0xAC 0x00)";
                rec.Category = "ACK";
                rec.StreamName = "ACK";
                rec.PayloadText = $"{status} Mission=0x{pl[2]:X2}";
                AddLinkEventLocked(rec.TimestampUtc, "ACK", rec.PayloadText, rec.RssiDbm);
                return;
            }

            if (plen >= 3 && pl[0] == 0xEE)
            {
                rec.FlashSource = "LIVE";
                if (pl[1] != 0x00 && pl[1] != 0x01)
                {
                    string errDesc = pl[1] == 0x05 ? "Flash Empty / Out of Range"
                                   : pl[1] == 0x02 ? "Invalid Cmd / Auth Failed"
                                   : pl[1] == 0x03 ? "Busy / Timeout"
                                   : pl[1] == 0x04 ? "Hardware / Flash Error"
                                   : "Error";
                    rec.Category = "NACK";
                    rec.StreamName = "NACK";
                    rec.PayloadText = $"NACK (0xEE) err=0x{pl[1]:X2} ({errDesc}) mission=0x{pl[2]:X2}";
                    AddLinkEventLocked(rec.TimestampUtc, "NACK", rec.PayloadText, rec.RssiDbm);
                }
                else
                {
                    rec.Category = "ACK";
                    rec.StreamName = "ACK";
                    rec.PayloadText = $"ACK COMPLETED (0xEE 0x{pl[1]:X2}) mission=0x{pl[2]:X2}";
                    AddLinkEventLocked(rec.TimestampUtc, "ACK", rec.PayloadText, rec.RssiDbm);
                }
                return;
            }

            if (plen >= 3 && pl[0] == 0xFF)
            {
                rec.FlashSource = "LIVE";
                rec.Category = "NACK";
                rec.StreamName = "NACK";
                rec.PayloadText = $"NACK (0xFF) err=0x{pl[1]:X2}";
                AddLinkEventLocked(rec.TimestampUtc, "NACK", rec.PayloadText, rec.RssiDbm);
                return;
            }

            // 128-byte Housekeeping packet (HK1: F1 55AA, HK2: F2 66BB)
            bool hasF1 = plen == 128 && ((pl[32] == 0x55 && pl[33] == 0xAA) || (pl[32] == 0xAA && pl[33] == 0x55));
            bool hasF2 = plen == 128 && ((pl[70] == 0x66 && pl[71] == 0xBB) || (pl[70] == 0xBB && pl[71] == 0x66));
            if (plen == 128 && (hasF1 || hasF2))
            {
                var hkPkt = inputDialogHK.DecodeSingleHKPayload(pl);
                if (hkPkt != null)
                {
                    rec.FlashSource = "LIVE";
                    hkPkt.FlashSource = "LIVE";
                    hkPkt.CallSign = callSign;
                    hkPkt.FullAx25Hex = rec.FullAx25Hex;
                    rec.Category = hkPkt.HkType;
                    rec.StreamName = hkPkt.HkType;
                    rec.PktNum = unchecked((int)hkPkt.Seq);
                    int lost = RecordHkPacketLocked(hkPkt, rec.TimestampUtc, rec.RssiDbm, "LIVE", callSign, rec.FullAx25Hex);
                    rec.SeqGapLost = lost;
                    rec.PayloadText = hkPkt.IsHk2ImuOnly
                        ? $"HK2 Seq=#{hkPkt.Seq} G={hkPkt.GyroXDps:F2},{hkPkt.GyroYDps:F2},{hkPkt.GyroZDps:F2} dps M={hkPkt.MagXUt:F1},{hkPkt.MagYUt:F1},{hkPkt.MagZUt:F1} uT"
                        : $"HK1 Seq=#{hkPkt.Seq} Bat={hkPkt.BatV:F2}V Sol={hkPkt.SolV:F2}V Bus={hkPkt.BusV:F2}V BatT={hkPkt.BatT:F1}C";
                    return;
                }
            }

            // Camera (CA FE / FE CA) or Flash (DA DB / DB DA / F0 FD / FD F0) chunk
            if (plen >= 14 && IsChunkMagic(pl[0], pl[1], out bool isCam))
            {
                const int hdrLen = 14;
                int pktIdx = pl[2] | (pl[3] << 8);
                int total = pl[4] | (pl[5] << 8);
                uint offset = (uint)(pl[6] | (pl[7] << 8) | (pl[8] << 16) | (pl[9] << 24));
                int dataLen = pl[10] | (pl[11] << 8);
                byte status = pl[12];
                int maxData = plen - hdrLen;
                if (dataLen <= 0 || dataLen > maxData) dataLen = maxData;

                byte[] chunkData = new byte[dataLen];
                if (dataLen > 0) Buffer.BlockCopy(pl, hdrLen, chunkData, 0, dataLen);

                string flashSrc = string.IsNullOrEmpty(_activeFlashSource) ? "FM-1" : _activeFlashSource;
                rec.FlashSource = flashSrc;

                int pktNum1 = pktIdx + 1;
                rec.PktNum = pktNum1;
                rec.TotalPkts = total;
                rec.FlashAddr = offset;

                if (isCam)
                {
                    rec.Category = "CAMERA";
                    rec.StreamName = "CAMERA";
                    ulong camFlashAddr = ResolveCameraFlashAddress(offset, _activeCameraPartitionBase);
                    rec.FlashAddr = camFlashAddr;
                    int lost = RecordCameraChunkLocked(pktNum1, total, offset, camFlashAddr, dataLen, status, chunkData, rec.TimestampUtc, rec.RssiDbm, flashSrc, callSign, rec.FullAx25Hex);
                    rec.SeqGapLost = lost;
                    rec.PayloadText = $"[{flashSrc}] CAMERA Pkt {pktNum1}/{total} off=0x{offset:X4} addr=0x{camFlashAddr:X8} len={dataLen} status={status}";
                }
                else
                {
                    string mission = DetermineFlashMission(offset, chunkData, _activeDownloadMission);
                    rec.Category = mission;
                    rec.StreamName = mission;
                    int lost = RecordFlashChunkLocked(mission, pktNum1, total, offset, dataLen, status, chunkData, rec.TimestampUtc, rec.RssiDbm, flashSrc, callSign, rec.FullAx25Hex);
                    rec.SeqGapLost = lost;
                    string decodedSys = TryDecodeSystemFlashSummary(offset, chunkData);
                    rec.PayloadText = !string.IsNullOrEmpty(decodedSys)
                        ? $"[{flashSrc}] {mission} Pkt {pktNum1}/{total} | {decodedSys}"
                        : $"[{flashSrc}] {mission} Pkt {pktNum1}/{total} addr=0x{offset:X8} len={dataLen} status={status}";
                }
                return;
            }

            // ASCII / PONG / Beacon / Raw
            rec.FlashSource = "LIVE";
            string ascii = BytesToPrintableAscii(pl, 0, plen);
            rec.PayloadText = ascii;
            if (ascii.IndexOf("ALIVE", StringComparison.OrdinalIgnoreCase) >= 0 ||
                ascii.IndexOf("PONG", StringComparison.OrdinalIgnoreCase) >= 0)
            {
                rec.Category = "PONG";
                rec.StreamName = "PONG";
                AddLinkEventLocked(rec.TimestampUtc, "PONG_RX", ascii.Trim(), rec.RssiDbm);
            }
            else if (plen >= 1 && (pl[0] == 0xB1 || pl[0] == 0xB2))
            {
                rec.Category = "BEACON";
                rec.StreamName = pl[0] == 0xB1 ? "BEACON_T1" : "BEACON_T2";
            }
            else if (IsMostlyPrintable(pl))
            {
                rec.Category = "ASCII";
                rec.StreamName = "ASCII";
            }
            else
            {
                rec.Category = "RAW";
                rec.StreamName = "RAW";
            }
        }

        private void AddLinkEventLocked(DateTime ts, string eventType, string details, int? rssi)
        {
            _linkEvents.Add(new LinkEventRecord
            {
                Index = _linkEvents.Count + 1,
                TimestampUtc = ts,
                ElapsedSec = Math.Round((ts - SessionStartUtc).TotalSeconds, 3),
                EventType = eventType,
                RssiDbm = rssi,
                Details = details ?? ""
            });
        }

        /// <summary>
        /// Feed an incoming serial/text line (from STM32WL55 UART or PlutoSdrLink CW/text stream).
        /// Always captures CW beacons; for AX.25/HK/CAM/FLASH/raw 7E..7E hex packets, captures them
        /// when not already captured directly via PlutoSdrLink.OnAx25FrameDecoded.
        /// Returns true if a telemetry/packet/CW record was stored.
        /// </summary>
        public bool ProcessIncomingLine(string rawLine)
        {
            if (string.IsNullOrWhiteSpace(rawLine)) return false;
            string line = rawLine.Trim();
            DateTime now = DateTime.UtcNow;

            lock (_sync)
            {
                // Always track RSSI from CW heartbeats/carriers & capture CW beacons
                if (line.Contains("\"CWSIG\"") || line.Contains("\"CWCAR\"") ||
                    line.Contains("[CW] Carrier detected") || line.Contains("[CW] Tuning carrier"))
                {
                    Match mRssi = Regex.Match(line, "\"rssi\"\\s*:\\s*(-?\\d+)");
                    if (!mRssi.Success) mRssi = Regex.Match(line, @"RSSI\s+(-?\d+)");
                    if (mRssi.Success && int.TryParse(mRssi.Groups[1].Value, out int r))
                    {
                        _lastCwRssi = r;
                    }
                    if (line.Contains("\"CWCAR\"") || line.Contains("[CW] Tuning carrier"))
                    {
                        _cwRawLog.Add($"[{now:yyyy-MM-dd HH:mm:ss}] {line}");
                    }
                    return false;
                }

                if (line.Contains("\"CWRX\""))
                {
                    _cwRawLog.Add($"[{now:yyyy-MM-dd HH:mm:ss}] {line}");
                    Match m = Regex.Match(line, "\"text\"\\s*:\\s*\"([^\"]*)\"");
                    if (m.Success)
                    {
                        string txt = m.Groups[1].Value.Trim();
                        RecordCwBeaconLocked(txt, now, _lastCwRssi, null);
                        return true;
                    }
                    return false;
                }

                if (line.Contains("[CW DECODED]"))
                {
                    _cwRawLog.Add($"[{now:yyyy-MM-dd HH:mm:ss}] {line}");
                    string txt = line.Substring(line.IndexOf("[CW DECODED]") + "[CW DECODED]".Length).Trim();
                    RecordCwBeaconLocked(txt, now, _lastCwRssi, null);
                    return true;
                }

                if (line.Contains("[CW TLM-1]"))
                {
                    _cwRawLog.Add($"[{now:yyyy-MM-dd HH:mm:ss}] {line}");
                    RecordCwTlm1LineLocked(line, now);
                    return true;
                }

                if (line.Contains("[CW TLM-2]"))
                {
                    _cwRawLog.Add($"[{now:yyyy-MM-dd HH:mm:ss}] {line}");
                    RecordCwTlm2LineLocked(line, now);
                    return true;
                }

                // Skip AX.25 text-line parsing when PlutoSdrLink already feeds exact binary AX.25 frames
                if (_plutoDirectMode) return false;

                // ---- STM32WL55 Ground Station UART protocol parsing ----
                if (line.StartsWith("[GS RX] Packet #", StringComparison.OrdinalIgnoreCase))
                {
                    Match mRssi = Regex.Match(line, @"RSSI=(-?\d+)");
                    Match mSnr = Regex.Match(line, @"SNR=(-?\d+)");
                    if (mRssi.Success && int.TryParse(mRssi.Groups[1].Value, out int rv)) _uartLastRssi = rv;
                    if (mSnr.Success && int.TryParse(mSnr.Groups[1].Value, out int sv)) _uartLastSnr = sv;
                    _uartLastRawHex = "";
                    return false;
                }

                // Exact raw on-air G3RUH bytes from STM32WL55 GS
                if (line.StartsWith("[GS-RAW-HEX]", StringComparison.OrdinalIgnoreCase))
                {
                    string hexPart = line.Substring("[GS-RAW-HEX]".Length).Trim();
                    string hexOnly = Regex.Replace(hexPart, @"[^0-9a-fA-F]", "");
                    if (hexOnly.Length >= 2 && hexOnly.Length % 2 == 0)
                    {
                        byte[] rawBytes = HexToBytes(hexOnly);
                        _uartLastRawHex = BytesToSpacedHex(rawBytes, 0, rawBytes.Length);
                    }
                    return false;
                }

                // Exact decoded AX.25 G3RUH frame (7E ... 7E) from STM32WL55 GS
                if (line.StartsWith("[GS-AX25-HEX]", StringComparison.OrdinalIgnoreCase))
                {
                    string hexPart = line.Substring("[GS-AX25-HEX]".Length).Trim();
                    string hexOnly = Regex.Replace(hexPart, @"[^0-9a-fA-F]", "");
                    if (hexOnly.Length >= 36 && hexOnly.Length % 2 == 0)
                    {
                        byte[] fullFrame = HexToBytes(hexOnly);
                        if (RecordRealHexAx25FrameLocked(fullFrame, _uartLastRawHex, "STM32WL55_UART", now, _uartLastRssi, _uartLastSnr))
                        {
                            _uartLastAx25Utc = now;
                            _uartLastRawHex = "";
                            return true;
                        }
                    }
                    return false;
                }

                // Standalone raw 7E ... 7E AX.25 hex packet (single-line or multi-line "7e\n<body hex>\n7e")
                if (TryProcessRaw7eHexLineLocked(line, now))
                {
                    return true;
                }

                if (line.IndexOf("DECODE FAILED", StringComparison.OrdinalIgnoreCase) >= 0)
                {
                    var failRec = new RawAx25FrameRecord
                    {
                        FrameIndex = _rawAx25.Count + 1,
                        TimestampUtc = now,
                        ElapsedSec = Math.Round((now - SessionStartUtc).TotalSeconds, 3),
                        SourceLink = "STM32WL55_UART",
                        DestCall = _uartLastDest,
                        SrcCall = _uartLastSrc,
                        CrcOk = false,
                        RssiDbm = _uartLastRssi,
                        SnrDb = _uartLastSnr,
                        Category = "CRC_ERROR",
                        StreamName = "CRC_ERROR",
                        RawOnAirHex = _uartLastRawHex ?? "",
                        PayloadText = line
                    };
                    _rawAx25.Add(failRec);
                    _uartLastRawHex = "";
                    AddLinkEventLocked(now, "CRC_FAIL", line, _uartLastRssi);
                    return true;
                }

                if (line.StartsWith("[GS RX] FROM:", StringComparison.OrdinalIgnoreCase))
                {
                    Match mFt = Regex.Match(line, @"FROM:\s*(\S+)\s+TO:\s*(\S+)");
                    if (mFt.Success)
                    {
                        _uartLastSrc = mFt.Groups[1].Value.Trim();
                        _uartLastDest = mFt.Groups[2].Value.Trim();
                    }
                    return false;
                }

                // If [GS-AX25-HEX] already captured this exact packet < 1.2s ago, skip duplicate reconstructed rows
                bool alreadyCapturedByExactAx25 = (now - _uartLastAx25Utc).TotalMilliseconds < 1200.0;

                // HK JSON from STM32WL55 UART
                if (line.IndexOf("\"type\":\"HK\"", StringComparison.OrdinalIgnoreCase) >= 0)
                {
                    if (alreadyCapturedByExactAx25) return false;
                    Match mHex = Regex.Match(line, "\"hex\"\\s*:\\s*\"([0-9a-fA-F]+)\"");
                    Match mRssi = Regex.Match(line, "\"rssi\"\\s*:\\s*(-?\\d+)");
                    int? rssi = mRssi.Success && int.TryParse(mRssi.Groups[1].Value, out int rv) ? (int?)rv : _uartLastRssi;
                    if (mHex.Success && mHex.Groups[1].Value.Length >= 256)
                    {
                        byte[] payload = HexToBytes(mHex.Groups[1].Value.Substring(0, 256));
                        if (!IsAllZeroOrAllFf(payload))
                        {
                            RecordReconstructedUartFrameLocked(payload, now, rssi, _uartLastSnr);
                            return true;
                        }
                    }
                    return false;
                }

                // CAMERA JSON from STM32WL55 UART
                if (line.IndexOf("\"type\":\"CAMERA\"", StringComparison.OrdinalIgnoreCase) >= 0)
                {
                    if (alreadyCapturedByExactAx25) return false;
                    Match mPkt = Regex.Match(line, "\"pkt\"\\s*:\\s*(\\d+)");
                    Match mTot = Regex.Match(line, "\"total\"\\s*:\\s*(\\d+)");
                    Match mOff = Regex.Match(line, "\"offset\"\\s*:\\s*(\\d+)");
                    Match mLen = Regex.Match(line, "\"len\"\\s*:\\s*(\\d+)");
                    Match mHex = Regex.Match(line, "\"hex\"\\s*:\\s*\"([0-9a-fA-F]+)\"");
                    if (mHex.Success)
                    {
                        byte[] data = HexToBytes(mHex.Groups[1].Value);
                        if (!IsAllZeroOrAllFf(data))
                        {
                            int pkt = mPkt.Success ? int.Parse(mPkt.Groups[1].Value) : (_camChunks.Count + 1);
                            int tot = mTot.Success ? int.Parse(mTot.Groups[1].Value) : 0;
                            uint off = mOff.Success ? uint.Parse(mOff.Groups[1].Value) : (uint)((pkt - 1) * 128);
                            int dlen = mLen.Success ? int.Parse(mLen.Groups[1].Value) : data.Length;
                            byte[] fullPayload = BuildChunkPayload(0xCA, 0xFE, (ushort)(pkt > 0 ? pkt - 1 : 0), (ushort)tot, off, (ushort)dlen, 0, data);
                            RecordReconstructedUartFrameLocked(fullPayload, now, _uartLastRssi, _uartLastSnr);
                            return true;
                        }
                    }
                    return false;
                }

                // FLASH JSON header from STM32WL55 UART (followed immediately by [FLASH-HEX] line)
                if (line.IndexOf("\"type\":\"FLASH\"", StringComparison.OrdinalIgnoreCase) >= 0)
                {
                    if (alreadyCapturedByExactAx25) return false;
                    Match mPkt = Regex.Match(line, "\"pkt\"\\s*:\\s*(\\d+)");
                    Match mTot = Regex.Match(line, "\"total\"\\s*:\\s*(\\d+)");
                    Match mAddr = Regex.Match(line, "\"addr\"\\s*:\\s*(\\d+)");
                    Match mLen = Regex.Match(line, "\"len\"\\s*:\\s*(\\d+)");
                    Match mStat = Regex.Match(line, "\"status\"\\s*:\\s*(\\d+)");
                    _pendingUartFlash = new FlashChunkRecord
                    {
                        TimestampUtc = now,
                        RssiDbm = _uartLastRssi,
                        PktNum = mPkt.Success ? int.Parse(mPkt.Groups[1].Value) : 0,
                        TotalPkts = mTot.Success ? int.Parse(mTot.Groups[1].Value) : 0,
                        FlashAddr = mAddr.Success ? ulong.Parse(mAddr.Groups[1].Value) : 0,
                        DataLen = mLen.Success ? int.Parse(mLen.Groups[1].Value) : 0,
                        Status = mStat.Success ? (byte)int.Parse(mStat.Groups[1].Value) : (byte)0
                    };
                    return false;
                }

                if (line.IndexOf("[FLASH-HEX]", StringComparison.OrdinalIgnoreCase) >= 0)
                {
                    if (alreadyCapturedByExactAx25) { _pendingUartFlash = null; return false; }
                    int idx = line.IndexOf("[FLASH-HEX]", StringComparison.OrdinalIgnoreCase) + "[FLASH-HEX]".Length;
                    string hexOnly = Regex.Replace(line.Substring(idx), @"[^0-9a-fA-F]", "");
                    bool recorded = false;
                    if (hexOnly.Length >= 4 && hexOnly.Length % 2 == 0)
                    {
                        byte[] data = HexToBytes(hexOnly);
                        if (!IsAllZeroOrAllFf(data))
                        {
                            int pkt = _pendingUartFlash != null ? _pendingUartFlash.PktNum : 1;
                            int tot = _pendingUartFlash != null ? _pendingUartFlash.TotalPkts : 0;
                            uint addr = _pendingUartFlash != null ? (uint)_pendingUartFlash.FlashAddr : 0;
                            byte stat = _pendingUartFlash != null ? _pendingUartFlash.Status : (byte)0;
                            byte[] fullPayload = BuildChunkPayload(0xDA, 0xDB, (ushort)(pkt > 0 ? pkt - 1 : 0), (ushort)tot, addr, (ushort)data.Length, stat, data);
                            RecordReconstructedUartFrameLocked(fullPayload, now, _uartLastRssi, _uartLastSnr);
                            recorded = true;
                        }
                    }
                    _pendingUartFlash = null;
                    return recorded;
                }

                // ACK / NACK / PONG from STM32WL55 UART
                if (line.IndexOf("\"type\":\"ACK\"", StringComparison.OrdinalIgnoreCase) >= 0)
                {
                    if (alreadyCapturedByExactAx25) return false;
                    Match mMsg = Regex.Match(line, "\"msg\"\\s*:\\s*\"([^\"]+)\"");
                    string msg = mMsg.Success ? mMsg.Groups[1].Value : line;
                    RecordUartTextFrameLocked("ACK", "ACK", msg, now);
                    return true;
                }
                if (line.IndexOf("\"type\":\"NACK\"", StringComparison.OrdinalIgnoreCase) >= 0)
                {
                    if (alreadyCapturedByExactAx25) return false;
                    Match mMsg = Regex.Match(line, "\"msg\"\\s*:\\s*\"([^\"]+)\"");
                    string msg = mMsg.Success ? mMsg.Groups[1].Value : line;
                    RecordUartTextFrameLocked("NACK", "NACK", msg, now);
                    return true;
                }
                if (line.StartsWith("[GS RX] ASCII response:", StringComparison.OrdinalIgnoreCase))
                {
                    if (alreadyCapturedByExactAx25) return false;
                    string msg = line.Substring("[GS RX] ASCII response:".Length).Trim().Trim('"');
                    string cat = (msg.IndexOf("ALIVE", StringComparison.OrdinalIgnoreCase) >= 0 ||
                                  msg.IndexOf("PONG", StringComparison.OrdinalIgnoreCase) >= 0) ? "PONG" : "ASCII";
                    RecordUartTextFrameLocked(cat, cat, msg, now);
                    return true;
                }
            }
            return false;
        }

        private bool TryProcessRaw7eHexLineLocked(string line, DateTime now)
        {
            // Only consider pure space-separated hex byte lines (e.g. "7e", "9c 8a a0 ...", or "7e 9c 8a ... 7e")
            if (!Regex.IsMatch(line, @"^[0-9a-fA-F]{2}(\s+[0-9a-fA-F]{2})*$"))
            {
                if (_inRaw7eBlock)
                {
                    _inRaw7eBlock = false;
                    _raw7eHexAccum.Clear();
                }
                return false;
            }

            string compact = Regex.Replace(line, @"\s+", "").ToUpperInvariant();
            if (compact.Length < 2 || compact.Length % 2 != 0) return false;

            // Case 1: Single-line complete frame "7E <body >= 18B> 7E"
            if (compact.Length >= 40 && compact.StartsWith("7E") && compact.EndsWith("7E"))
            {
                _inRaw7eBlock = false;
                _raw7eHexAccum.Clear();
                byte[] frameBytes = HexToBytes(compact);
                return RecordRealHexAx25FrameLocked(frameBytes, _uartLastRawHex, "RAW_HEX_STREAM", now, _uartLastRssi, _uartLastSnr);
            }

            // Case 2: Multi-line frame: "7e" -> "<hex body>" -> "7e"
            if (compact == "7E")
            {
                if (!_inRaw7eBlock)
                {
                    _inRaw7eBlock = true;
                    _raw7eHexAccum.Clear();
                    _raw7eHexAccum.Append("7E");
                    return false;
                }
                else
                {
                    if (_raw7eHexAccum.Length >= 38)
                    {
                        _raw7eHexAccum.Append("7E");
                        byte[] frameBytes = HexToBytes(_raw7eHexAccum.ToString());
                        _inRaw7eBlock = false;
                        _raw7eHexAccum.Clear();
                        return RecordRealHexAx25FrameLocked(frameBytes, _uartLastRawHex, "RAW_HEX_STREAM", now, _uartLastRssi, _uartLastSnr);
                    }
                    // Back-to-back 7E flags before payload: keep block open
                    _raw7eHexAccum.Clear();
                    _raw7eHexAccum.Append("7E");
                    return false;
                }
            }

            if (_inRaw7eBlock)
            {
                if (_raw7eHexAccum.Length + compact.Length <= 800)
                {
                    _raw7eHexAccum.Append(compact);
                }
                else
                {
                    _inRaw7eBlock = false;
                    _raw7eHexAccum.Clear();
                }
            }
            return false;
        }

        private bool RecordRealHexAx25FrameLocked(byte[] frameInput, string rawOnAirHex, string sourceLink, DateTime ts, int? rssi, int? snr)
        {
            if (frameInput == null || frameInput.Length < 18) return false;

            // Strip outer 0x7E flags if present to get body+FCS
            int start = 0;
            int end = frameInput.Length;
            while (start < end && frameInput[start] == 0x7E) start++;
            while (end > start && frameInput[end - 1] == 0x7E) end--;
            int bodyWithFcsLen = end - start;
            if (bodyWithFcsLen < 18) return false;

            byte[] rawWithFcs = new byte[bodyWithFcsLen];
            Buffer.BlockCopy(frameInput, start, rawWithFcs, 0, bodyWithFcsLen);

            byte[] fullWithFlags = new byte[bodyWithFcsLen + 2];
            fullWithFlags[0] = 0x7E;
            Buffer.BlockCopy(rawWithFcs, 0, fullWithFlags, 1, bodyWithFcsLen);
            fullWithFlags[fullWithFlags.Length - 1] = 0x7E;

            ushort calcFcs = PlutoSdrLink.Crc16X25(rawWithFcs, 0, bodyWithFcsLen - 2);
            ushort rxFcsLe = (ushort)(rawWithFcs[bodyWithFcsLen - 2] | (rawWithFcs[bodyWithFcsLen - 1] << 8));
            ushort rxFcsBe = (ushort)((rawWithFcs[bodyWithFcsLen - 2] << 8) | rawWithFcs[bodyWithFcsLen - 1]);
            bool crcOk = (calcFcs == rxFcsLe || calcFcs == rxFcsBe);
            ushort rxFcs = (calcFcs == rxFcsBe) ? rxFcsBe : rxFcsLe;

            var destSb = new StringBuilder(6);
            for (int i = 0; i < 6; i++)
            {
                char ch = (char)((rawWithFcs[i] >> 1) & 0x7F);
                destSb.Append(ch >= 32 && ch <= 126 ? ch : '?');
            }
            int destSsid = (rawWithFcs[6] >> 1) & 0x0F;

            var srcSb = new StringBuilder(6);
            for (int i = 7; i < 13; i++)
            {
                char ch = (char)((rawWithFcs[i] >> 1) & 0x7F);
                srcSb.Append(ch >= 32 && ch <= 126 ? ch : '?');
            }
            int srcSsid = (rawWithFcs[13] >> 1) & 0x0F;

            int plen = Math.Max(0, bodyWithFcsLen - 18);
            byte[] payload = new byte[plen];
            if (plen > 0) Buffer.BlockCopy(rawWithFcs, 16, payload, 0, plen);

            var rec = new RawAx25FrameRecord
            {
                FrameIndex = _rawAx25.Count + 1,
                TimestampUtc = ts,
                ElapsedSec = Math.Round((ts - SessionStartUtc).TotalSeconds, 3),
                SourceLink = sourceLink ?? "STM32WL55_UART",
                DestCall = destSb.ToString().Trim(),
                DestSsid = destSsid,
                SrcCall = srcSb.ToString().Trim(),
                SrcSsid = srcSsid,
                Control = rawWithFcs[14],
                Pid = rawWithFcs[15],
                FcsRx = rxFcs,
                FcsCalc = calcFcs,
                CrcOk = crcOk,
                RssiDbm = rssi,
                SnrDb = snr,
                FullFrameLen = fullWithFlags.Length,
                PayloadLen = plen,
                RawOnAirHex = rawOnAirHex ?? "",
                FullAx25Hex = BytesToSpacedHex(fullWithFlags, 0, fullWithFlags.Length),
                PayloadHex = BytesToSpacedHex(payload, 0, plen),
                PayloadBytes = payload
            };

            if (!crcOk)
            {
                rec.Category = "CRC_ERROR";
                rec.StreamName = "CRC_ERROR";
                rec.PayloadText = BytesToPrintableAscii(payload, 0, plen);
                _rawAx25.Add(rec);
                AddLinkEventLocked(ts, "CRC_FAIL", $"AX.25 CRC mismatch len={rec.FullFrameLen}B rx=0x{rxFcs:X4} calc=0x{calcFcs:X4}", rssi);
                return true;
            }

            ClassifyAndDispatchPayloadLocked(rec);
            _rawAx25.Add(rec);
            return true;
        }

        private void RecordReconstructedUartFrameLocked(byte[] payload, DateTime ts, int? rssi, int? snr)
        {
            byte[] bodyWithFcs = PlutoSdrLink.BuildAx25UiFrame(_uartLastDest ?? "GROUND", 0, _uartLastSrc ?? "9NS2S2", 1, payload);
            byte[] fullWithFlags = new byte[bodyWithFcs.Length + 2];
            fullWithFlags[0] = 0x7E;
            Buffer.BlockCopy(bodyWithFcs, 0, fullWithFlags, 1, bodyWithFcs.Length);
            fullWithFlags[fullWithFlags.Length - 1] = 0x7E;
            ushort fcs = (ushort)(bodyWithFcs[bodyWithFcs.Length - 2] | (bodyWithFcs[bodyWithFcs.Length - 1] << 8));

            var rec = new RawAx25FrameRecord
            {
                FrameIndex = _rawAx25.Count + 1,
                TimestampUtc = ts,
                ElapsedSec = Math.Round((ts - SessionStartUtc).TotalSeconds, 3),
                SourceLink = "STM32WL55_UART",
                DestCall = _uartLastDest ?? "GROUND",
                DestSsid = 0,
                SrcCall = _uartLastSrc ?? "9NS2S2",
                SrcSsid = 1,
                Control = 0x03,
                Pid = 0xF0,
                FcsRx = fcs,
                FcsCalc = fcs,
                CrcOk = true,
                RssiDbm = rssi,
                SnrDb = snr,
                FullFrameLen = fullWithFlags.Length,
                PayloadLen = payload.Length,
                FullAx25Hex = BytesToSpacedHex(fullWithFlags, 0, fullWithFlags.Length),
                PayloadHex = BytesToSpacedHex(payload, 0, payload.Length),
                PayloadBytes = payload
            };
            ClassifyAndDispatchPayloadLocked(rec);
            _rawAx25.Add(rec);
        }

        private void RecordUartTextFrameLocked(string cat, string stream, string msg, DateTime ts)
        {
            byte[] payload = Encoding.ASCII.GetBytes(msg ?? "");
            byte[] bodyWithFcs = PlutoSdrLink.BuildAx25UiFrame(_uartLastDest ?? "GROUND", 0, _uartLastSrc ?? "9NS2S2", 1, payload);
            byte[] fullWithFlags = new byte[bodyWithFcs.Length + 2];
            fullWithFlags[0] = 0x7E;
            Buffer.BlockCopy(bodyWithFcs, 0, fullWithFlags, 1, bodyWithFcs.Length);
            fullWithFlags[fullWithFlags.Length - 1] = 0x7E;
            ushort fcs = (ushort)(bodyWithFcs[bodyWithFcs.Length - 2] | (bodyWithFcs[bodyWithFcs.Length - 1] << 8));

            var rec = new RawAx25FrameRecord
            {
                FrameIndex = _rawAx25.Count + 1,
                TimestampUtc = ts,
                ElapsedSec = Math.Round((ts - SessionStartUtc).TotalSeconds, 3),
                SourceLink = "STM32WL55_UART",
                DestCall = _uartLastDest ?? "GROUND",
                DestSsid = 0,
                SrcCall = _uartLastSrc ?? "9NS2S2",
                SrcSsid = 1,
                Control = 0x03,
                Pid = 0xF0,
                FcsRx = fcs,
                FcsCalc = fcs,
                CrcOk = true,
                RssiDbm = _uartLastRssi,
                SnrDb = _uartLastSnr,
                Category = cat,
                StreamName = stream,
                FullFrameLen = fullWithFlags.Length,
                PayloadLen = payload.Length,
                FullAx25Hex = BytesToSpacedHex(fullWithFlags, 0, fullWithFlags.Length),
                PayloadHex = BytesToSpacedHex(payload, 0, payload.Length),
                PayloadText = msg,
                PayloadBytes = payload
            };
            _rawAx25.Add(rec);
            AddLinkEventLocked(ts, cat == "PONG" ? "PONG_RX" : cat, msg, _uartLastRssi);
        }

        private static byte[] BuildChunkPayload(byte m0, byte m1, ushort pktIdx, ushort total, uint offset, ushort dataLen, byte status, byte[] data)
        {
            byte[] p = new byte[14 + data.Length];
            p[0] = m0; p[1] = m1;
            p[2] = (byte)(pktIdx & 0xFF); p[3] = (byte)((pktIdx >> 8) & 0xFF);
            p[4] = (byte)(total & 0xFF); p[5] = (byte)((total >> 8) & 0xFF);
            p[6] = (byte)(offset & 0xFF); p[7] = (byte)((offset >> 8) & 0xFF);
            p[8] = (byte)((offset >> 16) & 0xFF); p[9] = (byte)((offset >> 24) & 0xFF);
            p[10] = (byte)(dataLen & 0xFF); p[11] = (byte)((dataLen >> 8) & 0xFF);
            p[12] = status; p[13] = 0;
            Buffer.BlockCopy(data, 0, p, 14, data.Length);
            return p;
        }

        private void RecordCwBeaconLocked(string txt, DateTime now, int? rssi, string forcedType)
        {
            if (string.IsNullOrWhiteSpace(txt)) return;
            // Debounce identical CWRX + [CW DECODED] lines emitted back-to-back within 1.5 s
            if (string.Equals(txt, _lastCwText, StringComparison.OrdinalIgnoreCase) &&
                (now - _lastCwTextUtc).TotalMilliseconds < 1500.0)
            {
                return;
            }
            _lastCwText = txt;
            _lastCwTextUtc = now;

            var rec = ParseCwTextToRecord(txt, now, SessionStartUtc, _lastCwUtc, rssi, _cwBeacons.Count + 1);
            if (!string.IsNullOrEmpty(forcedType)) rec.CwType = forcedType;
            _lastCwUtc = now;
            _cwBeacons.Add(rec);
        }

        private void RecordCwTlm1LineLocked(string line, DateTime now)
        {
            // Enrich last CW beacon if within 2 seconds, else create a new record
            CwBeaconRecord target = (_cwBeacons.Count > 0 && (now - _cwBeacons[_cwBeacons.Count - 1].TimestampUtc).TotalSeconds < 2.5)
                ? _cwBeacons[_cwBeacons.Count - 1]
                : null;
            if (target == null)
            {
                target = new CwBeaconRecord
                {
                    Index = _cwBeacons.Count + 1,
                    TimestampUtc = now,
                    ElapsedSec = Math.Round((now - SessionStartUtc).TotalSeconds, 3),
                    IntervalSec = _lastCwUtc.HasValue ? (double?)Math.Round((now - _lastCwUtc.Value).TotalSeconds, 2) : null,
                    RssiDbm = _lastCwRssi,
                    CwType = "CW-1 (V/T)",
                    CallsignOk = true,
                    CompleteOk = true,
                    RawText = line
                };
                _lastCwUtc = now;
                _cwBeacons.Add(target);
            }
            target.CwType = "CW-1 (V/T)";
            Match m;
            if ((m = Regex.Match(line, @"BatV=([\d\.\-]+)V")).Success && TryParseDoubleInv(m.Groups[1].Value, out double v1)) target.BatV = v1;
            if ((m = Regex.Match(line, @"SolV=([\d\.\-]+)V")).Success && TryParseDoubleInv(m.Groups[1].Value, out double v2)) target.SolV = v2;
            if ((m = Regex.Match(line, @"AntT=([\d\.\-]+)C")).Success && TryParseDoubleInv(m.Groups[1].Value, out double t1)) target.AntT = t1;
            if ((m = Regex.Match(line, @"BatT=([\d\.\-]+)C")).Success && TryParseDoubleInv(m.Groups[1].Value, out double t2)) target.BatT = t2;
            if ((m = Regex.Match(line, @"BPBT=([\d\.\-]+)C")).Success && TryParseDoubleInv(m.Groups[1].Value, out double t3)) target.BpbT = t3;
        }

        private void RecordCwTlm2LineLocked(string line, DateTime now)
        {
            CwBeaconRecord target = (_cwBeacons.Count > 0 && (now - _cwBeacons[_cwBeacons.Count - 1].TimestampUtc).TotalSeconds < 2.5)
                ? _cwBeacons[_cwBeacons.Count - 1]
                : null;
            if (target == null)
            {
                target = new CwBeaconRecord
                {
                    Index = _cwBeacons.Count + 1,
                    TimestampUtc = now,
                    ElapsedSec = Math.Round((now - SessionStartUtc).TotalSeconds, 3),
                    IntervalSec = _lastCwUtc.HasValue ? (double?)Math.Round((now - _lastCwUtc.Value).TotalSeconds, 2) : null,
                    RssiDbm = _lastCwRssi,
                    CwType = "CW-2 (I/Flags)",
                    CallsignOk = true,
                    CompleteOk = true,
                    RawText = line
                };
                _lastCwUtc = now;
                _cwBeacons.Add(target);
            }
            target.CwType = "CW-2 (I/Flags)";
            Match m;
            if ((m = Regex.Match(line, @"3V3I=([\d\.\-]+)A")).Success && TryParseDoubleInv(m.Groups[1].Value, out double i1)) target.I3V3 = i1;
            if ((m = Regex.Match(line, @"SolI=([\d\.\-]+)A")).Success && TryParseDoubleInv(m.Groups[1].Value, out double i2)) target.SolI = i2;
            if ((m = Regex.Match(line, @"BatI=([\d\.\-]+)A")).Success && TryParseDoubleInv(m.Groups[1].Value, out double i3)) target.BatI = i3;
            if ((m = Regex.Match(line, @"F1=([\d\-]+)")).Success && int.TryParse(m.Groups[1].Value, out int f1)) target.Flag1 = f1;
            if ((m = Regex.Match(line, @"F2=([\d\-]+)")).Success && int.TryParse(m.Groups[1].Value, out int f2)) target.Flag2 = f2;
        }

        public static CwBeaconRecord ParseCwTextToRecord(string txt, DateTime ts, DateTime sessionStart, DateTime? prevCwTs, int? rssi, int index)
        {
            var rec = new CwBeaconRecord
            {
                Index = index,
                TimestampUtc = ts,
                ElapsedSec = Math.Round((ts - sessionStart).TotalSeconds, 3),
                IntervalSec = prevCwTs.HasValue ? (double?)Math.Round((ts - prevCwTs.Value).TotalSeconds, 2) : null,
                RssiDbm = rssi,
                CallsignOk = txt.IndexOf("9NS2S2", StringComparison.OrdinalIgnoreCase) >= 0 ||
                             txt.IndexOf("NEPAL", StringComparison.OrdinalIgnoreCase) >= 0,
                CompleteOk = inputDialogCW.IsCwBeaconComplete(txt),
                RawText = txt,
                CwType = "CW-RAW"
            };

            string[] tokens = txt.Split(new[] { ' ', '\t', ',', '|' }, StringSplitOptions.RemoveEmptyEntries);
            var voltages = new List<double>();
            var temps = new List<double>();
            var currents = new List<double>();
            var numbers = new List<int>();

            foreach (var tok in tokens)
            {
                Match mv = Regex.Match(tok, @"^([\d\.\-]+)[Vv]$");
                if (mv.Success && TryParseDoubleInv(mv.Groups[1].Value, out double dv)) { voltages.Add(dv); continue; }

                Match mt = Regex.Match(tok, @"^([\d\.\-]+)[Cc]$");
                if (mt.Success && TryParseDoubleInv(mt.Groups[1].Value, out double dt)) { temps.Add(dt); continue; }

                Match ma = Regex.Match(tok, @"^([\d\.\-]+)[Aa]$");
                if (ma.Success && TryParseDoubleInv(ma.Groups[1].Value, out double da)) { currents.Add(da); continue; }

                if (int.TryParse(tok, NumberStyles.Integer, CultureInfo.InvariantCulture, out int ni))
                {
                    numbers.Add(ni);
                }
            }

            if (voltages.Count >= 1) rec.BatV = voltages[0];
            if (voltages.Count >= 2) rec.SolV = voltages[1];
            if (temps.Count >= 1) rec.AntT = temps[0];
            if (temps.Count >= 2) rec.BatT = temps[1];
            if (temps.Count >= 3) rec.BpbT = temps[2];

            if (currents.Count >= 1) rec.I3V3 = currents[0];
            if (currents.Count >= 2) rec.SolI = currents[1];
            if (currents.Count >= 3) rec.BatI = currents[2];
            if (currents.Count >= 2 && numbers.Count >= 1) rec.Flag1 = numbers[0];
            if (currents.Count >= 2 && numbers.Count >= 2) rec.Flag2 = numbers[1];

            if (voltages.Count >= 1 || temps.Count >= 1) rec.CwType = "CW-1 (V/T)";
            else if (currents.Count >= 1) rec.CwType = "CW-2 (I/Flags)";

            return rec;
        }

        private int RecordHkPacketLocked(HKDecodedPacket pkt, DateTime now, int? rssi, string flashSource, string callSign, string fullAx25Hex)
        {
            uint? expected = null;
            int lostBefore = 0;
            string lossStatus = "OK";

            if (_lastHkSeq.HasValue)
            {
                expected = _lastHkSeq.Value + 1;
                if (pkt.Seq == _lastHkSeq.Value)
                {
                    lossStatus = "DUPLICATE";
                }
                else if (pkt.Seq > expected.Value && (pkt.Seq - expected.Value) < 100000)
                {
                    lostBefore = (int)(pkt.Seq - expected.Value);
                    lossStatus = $"LOST {lostBefore} PKT(S)";
                }
                else if (pkt.Seq < _lastHkSeq.Value)
                {
                    lossStatus = "OUT_OF_ORDER / RESET";
                }
            }
            _lastHkSeq = pkt.Seq;

            _hkRecords.Add(new HkTelemetryRecord
            {
                Index = _hkRecords.Count + 1,
                TimestampUtc = now,
                ElapsedSec = Math.Round((now - SessionStartUtc).TotalSeconds, 3),
                RssiDbm = rssi,
                FlashSource = string.IsNullOrEmpty(flashSource) ? "FM-1" : flashSource,
                CallSign = callSign ?? "",
                FullAx25Hex = fullAx25Hex ?? "",
                Packet = pkt,
                ExpectedSeq = expected,
                LostBefore = lostBefore,
                LossStatus = lossStatus
            });
            return lostBefore;
        }

        private int RecordCameraChunkLocked(int pktNum, int total, uint offset, ulong flashAddr, int dataLen, byte status, byte[] data, DateTime now, int? rssi, string flashSource, string callSign, string fullAx25Hex)
        {
            int lostBefore = ComputeStreamGapLocked("CAMERA_" + flashSource, pktNum, out string lossStatus);
            bool hasSoi = false, hasEoi = false;
            for (int i = 0; i < data.Length - 1; i++)
            {
                if (data[i] == 0xFF && data[i + 1] == 0xD8) hasSoi = true;
                if (data[i] == 0xFF && data[i + 1] == 0xD9) hasEoi = true;
            }

            _camChunks.Add(new CameraChunkRecord
            {
                Index = _camChunks.Count + 1,
                TimestampUtc = now,
                ElapsedSec = Math.Round((now - SessionStartUtc).TotalSeconds, 3),
                RssiDbm = rssi,
                FlashSource = string.IsNullOrEmpty(flashSource) ? "FM-1" : flashSource,
                CallSign = callSign ?? "",
                FullAx25Hex = fullAx25Hex ?? "",
                PktNum = pktNum,
                TotalPkts = total,
                Offset = offset,
                FlashAddr = flashAddr,
                DataLen = dataLen,
                Status = status,
                HasSoi = hasSoi,
                HasEoi = hasEoi,
                LostBefore = lostBefore,
                LossStatus = lossStatus,
                RawHex = BytesToSpacedHex(data, 0, data.Length),
                RawBytes = data
            });
            return lostBefore;
        }

        private int RecordFlashChunkLocked(string mission, int pktNum, int total, ulong flashAddr, int dataLen, byte status, byte[] data, DateTime now, int? rssi, string flashSource, string callSign, string fullAx25Hex)
        {
            string fSrc = string.IsNullOrEmpty(flashSource) ? "FM-1" : flashSource;
            int lostBefore = ComputeStreamGapLocked(mission + "_" + fSrc, pktNum, out string lossStatus);
            string hexCompact = BitConverter.ToString(data).Replace("-", "");

            var rec = new FlashChunkRecord
            {
                Index = (mission == "ADCS" ? _adcsPackets.Count : mission == "EPDM" ? _epdmPackets.Count : _otherFlashPackets.Count) + 1,
                TimestampUtc = now,
                ElapsedSec = Math.Round((now - SessionStartUtc).TotalSeconds, 3),
                RssiDbm = rssi,
                FlashSource = fSrc,
                CallSign = callSign ?? "",
                FullAx25Hex = fullAx25Hex ?? "",
                Mission = mission,
                PktNum = pktNum,
                TotalPkts = total,
                FlashAddr = flashAddr,
                DataLen = dataLen,
                Status = status,
                LostBefore = lostBefore,
                LossStatus = lossStatus,
                RawHex = BytesToSpacedHex(data, 0, data.Length),
                RawBytes = data
            };

            if (mission == "ADCS")
            {
                _adcsPackets.Add(rec);
                if (!_adcsHexStreams.TryGetValue(fSrc, out StringBuilder sb))
                {
                    sb = new StringBuilder();
                    _adcsHexStreams[fSrc] = sb;
                }
                if (pktNum == 1)
                {
                    sb.Clear();
                    _adcsHdrFlags[fSrc] = false;
                }
                sb.Append(hexCompact);
                DecodeAdcsStreamLocked(fSrc, now);
            }
            else if (mission == "EPDM")
            {
                _epdmPackets.Add(rec);
                if (!_epdmHexStreams.TryGetValue(fSrc, out StringBuilder sb))
                {
                    sb = new StringBuilder();
                    _epdmHexStreams[fSrc] = sb;
                }
                if (pktNum == 1)
                {
                    sb.Clear();
                    _epdmHdrFlags[fSrc] = false;
                }
                sb.Append(hexCompact);
                DecodeEpdmStreamLocked(fSrc, now);
            }
            else if (mission == "HK_1" || mission == "HK_2")
            {
                _otherFlashPackets.Add(rec);
                if (data.Length >= 128)
                {
                    var hk = inputDialogHK.DecodeSingleHKPayload(data);
                    if (hk != null)
                    {
                        hk.FlashSource = fSrc;
                        hk.CallSign = callSign ?? "";
                        hk.FullAx25Hex = fullAx25Hex ?? "";
                        if (mission == "HK_2")
                        {
                            hk.HkType = "HK2";
                            hk.IsHk2ImuOnly = true;
                        }
                        RecordHkPacketLocked(hk, now, rssi, fSrc, callSign, fullAx25Hex);
                    }
                }
            }
            else if (mission == "CAM_RGB" || mission == "CAM_NIR")
            {
                _otherFlashPackets.Add(rec);
                ulong camBase = (mission == "CAM_NIR") ? 0x05600000UL : 0x04800000UL;
                ulong camFlashAddr = (flashAddr >= camBase && flashAddr < camBase + 0x00E00000UL)
                    ? flashAddr
                    : ResolveCameraFlashAddress((uint)((pktNum > 0 ? pktNum - 1 : 0) * 128), camBase);
                RecordCameraChunkLocked(pktNum, total, (uint)(camFlashAddr - camBase), camFlashAddr, dataLen, status, data, now, rssi, fSrc, callSign, fullAx25Hex);
            }
            else
            {
                _otherFlashPackets.Add(rec);
            }

            return lostBefore;
        }

        private void DecodeAdcsStreamLocked(string flashSource, DateTime now)
        {
            if (!_adcsHexStreams.TryGetValue(flashSource, out StringBuilder sb)) return;
            _adcsHdrFlags.TryGetValue(flashSource, out bool hdrFound);
            _lastAdcsSeqs.TryGetValue(flashSource, out ushort? lastSeq);

            while (true)
            {
                string buf = sb.ToString();
                if (!hdrFound)
                {
                    int hdrIdx = buf.IndexOf("41444353", StringComparison.Ordinal);
                    if (hdrIdx < 0)
                    {
                        if (sb.Length > 6) sb.Remove(0, sb.Length - 6);
                        break;
                    }
                    sb.Remove(0, hdrIdx + 8);
                    hdrFound = true;
                    continue;
                }
                if (buf.Length >= 4 && buf.StartsWith("FFD9", StringComparison.Ordinal))
                {
                    while (sb.Length >= 4 && sb.ToString(0, 4) == "FFD9")
                    {
                        sb.Remove(0, 4);
                    }
                    hdrFound = false;
                    continue;
                }
                if (buf.Length < 48) break;

                string sh = buf.Substring(0, 48);
                sb.Remove(0, 48);

                ushort seq = Convert.ToUInt16(sh.Substring(0, 4), 16);
                int gap = 0;
                if (lastSeq.HasValue && seq > lastSeq.Value + 1 && (seq - lastSeq.Value) < 10000)
                {
                    gap = seq - lastSeq.Value - 1;
                }
                lastSeq = seq;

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

                _adcsSamples.Add(new AdcsSampleRecord
                {
                    SampleIndex = _adcsSamples.Count + 1,
                    TimestampUtc = now,
                    ElapsedSec = Math.Round((now - SessionStartUtc).TotalSeconds, 3),
                    FlashSource = flashSource,
                    Seq = seq,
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
                    RawHex = FormatSpacedHex(sh)
                });
            }

            _adcsHdrFlags[flashSource] = hdrFound;
            _lastAdcsSeqs[flashSource] = lastSeq;
        }

        private void DecodeEpdmStreamLocked(string flashSource, DateTime now)
        {
            if (!_epdmHexStreams.TryGetValue(flashSource, out StringBuilder sb)) return;
            _epdmHdrFlags.TryGetValue(flashSource, out bool hdrFound);

            while (true)
            {
                string buf = sb.ToString();
                if (!hdrFound)
                {
                    int hdrIdx = buf.IndexOf("4550444D", StringComparison.Ordinal);
                    if (hdrIdx < 0)
                    {
                        if (sb.Length > 6) sb.Remove(0, sb.Length - 6);
                        break;
                    }
                    sb.Remove(0, hdrIdx + 8);
                    hdrFound = true;
                    continue;
                }
                if (buf.Length >= 4 && buf.StartsWith("FFD9", StringComparison.Ordinal))
                {
                    while (sb.Length >= 4 && sb.ToString(0, 4) == "FFD9")
                    {
                        sb.Remove(0, 4);
                    }
                    hdrFound = false;
                    continue;
                }
                if (buf.Length < 96) break;

                string payload = buf.Substring(0, 96);
                sb.Remove(0, 96);

                double s1x = ReadInt32BE(payload, 0) / 100.0, s1y = ReadInt32BE(payload, 8) / 100.0, s1z = ReadInt32BE(payload, 16) / 100.0;
                double s2x = ReadInt32BE(payload, 24) / 100.0, s2y = ReadInt32BE(payload, 32) / 100.0, s2z = ReadInt32BE(payload, 40) / 100.0;
                double s3x = ReadInt32BE(payload, 48) / 100.0, s3y = ReadInt32BE(payload, 56) / 100.0, s3z = ReadInt32BE(payload, 64) / 100.0;
                double s4x = ReadInt32BE(payload, 72) / 100.0, s4y = ReadInt32BE(payload, 80) / 100.0, s4z = ReadInt32BE(payload, 88) / 100.0;

                _epdmSamples.Add(new EpdmSampleRecord
                {
                    FrameNum = _epdmSamples.Count + 1,
                    TimestampUtc = now,
                    ElapsedSec = Math.Round((now - SessionStartUtc).TotalSeconds, 3),
                    FlashSource = flashSource,
                    S1X = s1x, S1Y = s1y, S1Z = s1z, S1B = Math.Round(Math.Sqrt(s1x * s1x + s1y * s1y + s1z * s1z), 4),
                    S2X = s2x, S2Y = s2y, S2Z = s2z, S2B = Math.Round(Math.Sqrt(s2x * s2x + s2y * s2y + s2z * s2z), 4),
                    S3X = s3x, S3Y = s3y, S3Z = s3z, S3B = Math.Round(Math.Sqrt(s3x * s3x + s3y * s3y + s3z * s3z), 4),
                    S4X = s4x, S4Y = s4y, S4Z = s4z, S4B = Math.Round(Math.Sqrt(s4x * s4x + s4y * s4y + s4z * s4z), 4),
                    RawHex = FormatSpacedHex(payload)
                });
            }

            _epdmHdrFlags[flashSource] = hdrFound;
        }

        private int ComputeStreamGapLocked(string streamKey, int pktNum, out string status)
        {
            status = "OK";
            int lost = 0;
            if (pktNum <= 0) return 0;

            if (_lastStreamPkt.TryGetValue(streamKey, out int prev))
            {
                if (pktNum == prev)
                {
                    status = "DUPLICATE";
                }
                else if (pktNum > prev + 1)
                {
                    lost = pktNum - prev - 1;
                    status = $"LOST {lost} PKT(S)";
                }
                else if (pktNum < prev && pktNum == 1)
                {
                    status = "NEW_TRANSFER";
                }
                else if (pktNum < prev)
                {
                    status = "OUT_OF_ORDER";
                }
            }
            else if (pktNum > 1)
            {
                lost = pktNum - 1;
                status = $"MISSED START ({lost} PKT(S))";
            }

            _lastStreamPkt[streamKey] = pktNum;
            return lost;
        }

        private int ComputeTotalLossLocked()
        {
            int total = 0;
            total += ComputeHkLossStats(_hkRecords).MissingCount;
            total += ComputeIndexedLossWithAddresses("CAMERA", _camChunks.Select(c => Tuple.Create(c.PktNum, c.TotalPkts, c.FlashAddr))).MissingCount;
            total += ComputeIndexedLossWithAddresses("ADCS", _adcsPackets.Select(p => Tuple.Create(p.PktNum, p.TotalPkts, p.FlashAddr))).MissingCount;
            total += ComputeIndexedLossWithAddresses("EPDM", _epdmPackets.Select(p => Tuple.Create(p.PktNum, p.TotalPkts, p.FlashAddr))).MissingCount;
            total += _rawAx25.Count(r => !r.CrcOk);
            return total;
        }

        // ====================================================================
        // PACKET LOSS CALCULATION HELPERS
        // ====================================================================

        public static PacketLossStats ComputeIndexedLossWithAddresses(
            string streamName,
            IEnumerable<Tuple<int, int, ulong>> pktInfoList,
            ulong packetStrideBytes = 128UL)
        {
            var items = pktInfoList != null ? pktInfoList.Where(t => t != null && t.Item1 > 0).ToList() : new List<Tuple<int, int, ulong>>();
            var stats = new PacketLossStats { StreamName = streamName, ReceivedTotal = items.Count };

            if (items.Count == 0)
            {
                stats.MissingList = "None";
                return stats;
            }

            var allReceivedAddrs = new HashSet<ulong>(items.Select(t => t.Item3));

            // Group into transfer segments so resumed downloads with different start addresses or totals are tracked accurately
            var segments = new List<Tuple<ulong, int, HashSet<int>>>(); // (transferStartAddr, maxTotal, uniquePkts)
            ulong curStart = 0UL;
            int curTotal = 0;
            HashSet<int> curSet = null;
            int prevPkt = 0;

            foreach (var it in items)
            {
                int pkt = it.Item1;
                int tot = it.Item2;
                ulong addr = it.Item3;
                ulong strideOffset = (ulong)(pkt - 1) * packetStrideBytes;
                ulong tStart = addr >= strideOffset ? (addr - strideOffset) : addr;

                bool startNew = (curSet == null) ||
                                (tStart != curStart) ||
                                (tot > 0 && curTotal > 0 && tot != curTotal) ||
                                (pkt == 1 && prevPkt > 1);

                if (startNew)
                {
                    curStart = tStart;
                    curTotal = tot;
                    curSet = new HashSet<int>();
                    segments.Add(Tuple.Create(curStart, curTotal, curSet));
                }
                else if (tot > curTotal)
                {
                    curTotal = tot;
                    segments[segments.Count - 1] = Tuple.Create(curStart, curTotal, curSet);
                }

                curSet.Add(pkt);
                prevPkt = pkt;
            }

            int totalUnique = 0;
            int totalExpected = 0;
            var stillMissingForFormat = new List<MissingPacketEntry>();

            for (int sIdx = 0; sIdx < segments.Count; sIdx++)
            {
                ulong tStart = segments[sIdx].Item1;
                int maxTot = segments[sIdx].Item2;
                HashSet<int> uSet = segments[sIdx].Item3;
                if (uSet.Count == 0) continue;

                int expected = maxTot > 0 ? maxTot : uSet.Max();
                if (uSet.Max() > expected) expected = uSet.Max();

                totalUnique += uSet.Count;
                totalExpected += expected;

                var segMissing = new List<int>();
                for (int p = 1; p <= expected; p++)
                {
                    if (!uSet.Contains(p)) segMissing.Add(p);
                }

                for (int i = 0; i < segMissing.Count; i++)
                {
                    int p = segMissing[i];
                    int runLen = 1;
                    while (i + runLen < segMissing.Count && segMissing[i + runLen] == p + runLen)
                    {
                        runLen++;
                    }
                    ulong missAddr = tStart + (ulong)(p - 1) * packetStrideBytes;
                    ulong partBase = ResolvePartitionBase(missAddr, out string partName);
                    ulong relOff = missAddr >= partBase ? (missAddr - partBase) : missAddr;
                    uint skip = (uint)(relOff / packetStrideBytes);
                    bool recovered = allReceivedAddrs.Contains(missAddr);

                    var entry = new MissingPacketEntry
                    {
                        StreamName = streamName,
                        PartitionName = partName,
                        TransferNumber = sIdx + 1,
                        PacketNumber = p,
                        TotalExpected = expected,
                        FlashAddress = missAddr,
                        RelativeOffset = relOff,
                        SkipFromPartitionBase = skip,
                        ContiguousRunLength = runLen,
                        Status = recovered ? "RECOVERED" : "MISSING"
                    };
                    stats.MissingEntries.Add(entry);
                    if (!recovered) stillMissingForFormat.Add(entry);
                }
            }

            stats.UniqueReceived = totalUnique;
            stats.Duplicates = Math.Max(0, items.Count - totalUnique);
            stats.ExpectedTotal = totalExpected;
            stats.MissingCount = stillMissingForFormat.Count;
            stats.LossPercent = totalExpected > 0 ? Math.Round(100.0 * stats.MissingCount / totalExpected, 2) : 0.0;
            stats.MissingList = FormatMissingWithAddresses(stillMissingForFormat);
            return stats;
        }

        private static string FormatMissingWithAddresses(List<MissingPacketEntry> missing)
        {
            if (missing == null || missing.Count == 0) return "None";
            var parts = new List<string>();
            int i = 0;
            while (i < missing.Count)
            {
                var start = missing[i];
                var end = start;
                int j = i + 1;
                while (j < missing.Count &&
                       missing[j].TransferNumber == start.TransferNumber &&
                       missing[j].PacketNumber == end.PacketNumber + 1 &&
                       missing[j].FlashAddress == end.FlashAddress + 128UL)
                {
                    end = missing[j];
                    j++;
                }

                if (start.PacketNumber == end.PacketNumber)
                {
                    parts.Add($"#{start.PacketNumber} (0x{start.FlashAddress:X8})");
                }
                else
                {
                    parts.Add($"#{start.PacketNumber}-#{end.PacketNumber} (0x{start.FlashAddress:X8}..0x{end.FlashAddress:X8})");
                }

                if (parts.Count >= 25 && j < missing.Count)
                {
                    parts.Add($"... (+{missing.Count - j} more)");
                    break;
                }
                i = j;
            }
            return string.Join(", ", parts);
        }

        public static PacketLossStats ComputeIndexedLossStats(string streamName, IEnumerable<int> pktNums, IEnumerable<int> totals)
        {
            var nums = pktNums.Where(n => n > 0).ToList();
            var tots = totals.Where(t => t > 0).ToList();
            var stats = new PacketLossStats { StreamName = streamName, ReceivedTotal = nums.Count };

            if (nums.Count == 0)
            {
                stats.MissingList = "None";
                return stats;
            }

            var unique = new HashSet<int>(nums);
            stats.UniqueReceived = unique.Count;
            stats.Duplicates = nums.Count - unique.Count;

            int expected = tots.Count > 0 ? tots.Max() : unique.Max();
            if (unique.Max() > expected) expected = unique.Max();
            stats.ExpectedTotal = expected;

            var missing = new List<int>();
            for (int i = 1; i <= expected; i++)
            {
                if (!unique.Contains(i)) missing.Add(i);
            }

            stats.MissingCount = missing.Count;
            stats.LossPercent = expected > 0 ? Math.Round(100.0 * missing.Count / expected, 2) : 0.0;
            stats.MissingList = FormatMissingRanges(missing);
            return stats;
        }

        public static PacketLossStats ComputeHkLossStats(IEnumerable<HkTelemetryRecord> records)
        {
            var list = records != null ? records.Where(r => r.Packet != null).ToList() : new List<HkTelemetryRecord>();
            var stats = new PacketLossStats { StreamName = "HK_Telemetry", ReceivedTotal = list.Count };
            if (list.Count == 0)
            {
                stats.MissingList = "None";
                return stats;
            }

            var seqs = list.Select(r => r.Packet.Seq).ToList();
            var unique = new HashSet<uint>(seqs);
            stats.UniqueReceived = unique.Count;
            stats.Duplicates = seqs.Count - unique.Count;

            uint minSeq = unique.Min();
            uint maxSeq = unique.Max();
            long span = (long)maxSeq - (long)minSeq + 1L;
            if (span <= 0 || span > 100000)
            {
                // Sequence wrapped or reset across sessions — sum local gap counters
                int localLost = list.Sum(r => r.LostBefore);
                stats.ExpectedTotal = unique.Count + localLost;
                stats.MissingCount = localLost;
                stats.LossPercent = stats.ExpectedTotal > 0 ? Math.Round(100.0 * localLost / stats.ExpectedTotal, 2) : 0.0;
                stats.MissingList = localLost > 0 ? $"{localLost} gap(s) across reset" : "None";
                return stats;
            }

            var missing = new List<int>();
            for (uint s = minSeq; s <= maxSeq; s++)
            {
                if (!unique.Contains(s)) missing.Add(unchecked((int)s));
            }
            stats.ExpectedTotal = (int)span;
            stats.MissingCount = missing.Count;
            stats.LossPercent = span > 0 ? Math.Round(100.0 * missing.Count / span, 2) : 0.0;
            stats.MissingList = FormatMissingRanges(missing);
            return stats;
        }

        public static PacketLossStats ComputeAdcsSampleLossStats(IEnumerable<AdcsSampleRecord> samples)
        {
            var list = samples != null ? samples.ToList() : new List<AdcsSampleRecord>();
            var stats = new PacketLossStats { StreamName = "ADCS_Samples", ReceivedTotal = list.Count };
            if (list.Count == 0)
            {
                stats.MissingList = "None";
                return stats;
            }

            var unique = new HashSet<int>(list.Select(s => (int)s.Seq));
            stats.UniqueReceived = unique.Count;
            stats.Duplicates = list.Count - unique.Count;
            int minS = unique.Min();
            int maxS = unique.Max();
            int span = maxS - minS + 1;
            if (span <= 0 || span > 50000)
            {
                int gapSum = list.Sum(s => s.SeqGapLost);
                stats.ExpectedTotal = unique.Count + gapSum;
                stats.MissingCount = gapSum;
                stats.LossPercent = stats.ExpectedTotal > 0 ? Math.Round(100.0 * gapSum / stats.ExpectedTotal, 2) : 0.0;
                stats.MissingList = gapSum > 0 ? $"{gapSum} seq gap(s)" : "None";
                return stats;
            }

            var missing = new List<int>();
            for (int i = minS; i <= maxS; i++)
            {
                if (!unique.Contains(i)) missing.Add(i);
            }
            stats.ExpectedTotal = span;
            stats.MissingCount = missing.Count;
            stats.LossPercent = span > 0 ? Math.Round(100.0 * missing.Count / span, 2) : 0.0;
            stats.MissingList = FormatMissingRanges(missing);
            return stats;
        }

        private static string FormatMissingRanges(List<int> missing)
        {
            if (missing == null || missing.Count == 0) return "None";
            missing.Sort();
            var parts = new List<string>();
            int start = missing[0];
            int prev = missing[0];
            for (int i = 1; i < missing.Count; i++)
            {
                if (missing[i] == prev + 1)
                {
                    prev = missing[i];
                }
                else
                {
                    parts.Add(start == prev ? $"#{start}" : $"#{start}-#{prev}");
                    start = prev = missing[i];
                }
                if (parts.Count >= 40)
                {
                    parts.Add($"... (+{missing.Count - i} more)");
                    return string.Join(", ", parts);
                }
            }
            parts.Add(start == prev ? $"#{start}" : $"#{start}-#{prev}");
            return string.Join(", ", parts);
        }

        // ====================================================================
        // UNIFIED ONE-FOLDER SEPARATE-EXCEL EXPORT
        // ====================================================================

        /// <summary>
        /// Exports ALL received telemetry into ONE folder as separate Excel (.xlsx) workbooks:
        ///   - 01_Session_Packet_Loss_Summary.xlsx
        ///   - 02_Raw_AX25_G3RUH_Decoded.xlsx
        ///   - 03_CW_Beacon_Data.xlsx
        ///   - 04_HK_Telemetry_Data.xlsx
        ///   - 05_Camera_Data.xlsx (+ 05_Camera_Image.jpg if JPEG reassembled)
        ///   - 06_ADCS_Data.xlsx
        ///   - 07_EPDM_Data.xlsx
        ///   - 08_Other_Flash_Data.xlsx (only if other flash partitions received)
        ///   - 09_Raw_Terminal_Log.txt  (if rawConsoleText provided)
        /// </summary>
        public ExportFolderResult ExportAllToFolder(string targetFolder, string rawConsoleText = null)
        {
            ExcelPackage.LicenseContext = OfficeOpenXml.LicenseContext.NonCommercial;
            if (!Directory.Exists(targetFolder))
            {
                Directory.CreateDirectory(targetFolder);
            }

            List<RawAx25FrameRecord> rawAx25Snap;
            List<CwBeaconRecord> cwSnap;
            List<string> cwRawSnap;
            List<HkTelemetryRecord> hkSnap;
            List<CameraChunkRecord> camSnap;
            List<FlashChunkRecord> adcsPktSnap;
            List<AdcsSampleRecord> adcsSampleSnap;
            List<FlashChunkRecord> epdmPktSnap;
            List<EpdmSampleRecord> epdmSampleSnap;
            List<FlashChunkRecord> otherFlashSnap;
            List<LinkEventRecord> linkSnap;
            DateTime sessionStart;

            lock (_sync)
            {
                sessionStart = SessionStartUtc;
                rawAx25Snap = new List<RawAx25FrameRecord>(_rawAx25);
                cwSnap = new List<CwBeaconRecord>(_cwBeacons);
                cwRawSnap = new List<string>(_cwRawLog);
                hkSnap = new List<HkTelemetryRecord>(_hkRecords);
                camSnap = new List<CameraChunkRecord>(_camChunks);
                adcsPktSnap = new List<FlashChunkRecord>(_adcsPackets);
                adcsSampleSnap = new List<AdcsSampleRecord>(_adcsSamples);
                epdmPktSnap = new List<FlashChunkRecord>(_epdmPackets);
                epdmSampleSnap = new List<EpdmSampleRecord>(_epdmSamples);
                otherFlashSnap = new List<FlashChunkRecord>(_otherFlashPackets);
                linkSnap = new List<LinkEventRecord>(_linkEvents);
            }

            var result = new ExportFolderResult
            {
                FolderPath = targetFolder,
                RawAx25Count = rawAx25Snap.Count,
                RawAx25CrcFailCount = rawAx25Snap.Count(r => !r.CrcOk),
                CwCount = cwSnap.Count,
                HkCount = hkSnap.Count,
                CameraChunkCount = camSnap.Count,
                AdcsPacketCount = adcsPktSnap.Count,
                AdcsSampleCount = adcsSampleSnap.Count,
                EpdmPacketCount = epdmPktSnap.Count,
                EpdmSampleCount = epdmSampleSnap.Count
            };

            var hkLoss = ComputeHkLossStats(hkSnap);
            var camLoss = ComputeIndexedLossWithAddresses("CAMERA", camSnap.Select(c => Tuple.Create(c.PktNum, c.TotalPkts, c.FlashAddr)));
            var adcsLoss = ComputeIndexedLossWithAddresses("ADCS_Flash_Packets", adcsPktSnap.Select(p => Tuple.Create(p.PktNum, p.TotalPkts, p.FlashAddr)));
            var adcsSampleLoss = ComputeAdcsSampleLossStats(adcsSampleSnap);
            var epdmLoss = ComputeIndexedLossWithAddresses("EPDM_Flash_Packets", epdmPktSnap.Select(p => Tuple.Create(p.PktNum, p.TotalPkts, p.FlashAddr)));
            var otherFlashLoss = ComputeIndexedLossWithAddresses("Other_Flash_Packets", otherFlashSnap.Select(p => Tuple.Create(p.PktNum, p.TotalPkts, p.FlashAddr)));

            result.TotalDetectedLoss = hkLoss.MissingCount + camLoss.MissingCount + adcsLoss.MissingCount +
                                       epdmLoss.MissingCount + otherFlashLoss.MissingCount + result.RawAx25CrcFailCount;

            string pSummary = Path.Combine(targetFolder, "01_Session_Packet_Loss_Summary.xlsx");
            WriteSessionSummaryExcel(pSummary, sessionStart, rawAx25Snap, cwSnap, hkLoss, camLoss, adcsLoss, adcsSampleLoss, epdmLoss, epdmSampleSnap.Count, otherFlashLoss, linkSnap);
            result.CreatedFiles.Add(pSummary);

            string pAx25 = Path.Combine(targetFolder, "02_Raw_AX25_All_Packets.xlsx");
            WriteRawAx25Excel(pAx25, rawAx25Snap, hkLoss, camLoss, adcsLoss, epdmLoss);
            result.CreatedFiles.Add(pAx25);

            if (rawAx25Snap.Count > 0)
            {
                string pHexTxt = Path.Combine(targetFolder, "02_Raw_AX25_Hex_Packets.txt");
                WriteRawHexPacketsText(pHexTxt, rawAx25Snap);
                result.CreatedFiles.Add(pHexTxt);
            }

            string pCw = Path.Combine(targetFolder, "03_CW_Beacon_Data.xlsx");
            WriteCwBeaconExcel(pCw, cwSnap, cwRawSnap);
            result.CreatedFiles.Add(pCw);

            ExportFlashSubset(
                Path.Combine(targetFolder, "FM1_OBC"), "FM1",
                rawAx25Snap.Where(r => !string.Equals(r.FlashSource, "FM-2", StringComparison.OrdinalIgnoreCase)).ToList(),
                hkSnap.Where(r => !string.Equals(r.FlashSource, "FM-2", StringComparison.OrdinalIgnoreCase)).ToList(),
                camSnap.Where(r => !string.Equals(r.FlashSource, "FM-2", StringComparison.OrdinalIgnoreCase)).ToList(),
                adcsSampleSnap.Where(r => !string.Equals(r.FlashSource, "FM-2", StringComparison.OrdinalIgnoreCase)).ToList(),
                adcsPktSnap.Where(r => !string.Equals(r.FlashSource, "FM-2", StringComparison.OrdinalIgnoreCase)).ToList(),
                epdmSampleSnap.Where(r => !string.Equals(r.FlashSource, "FM-2", StringComparison.OrdinalIgnoreCase)).ToList(),
                epdmPktSnap.Where(r => !string.Equals(r.FlashSource, "FM-2", StringComparison.OrdinalIgnoreCase)).ToList(),
                otherFlashSnap.Where(r => !string.Equals(r.FlashSource, "FM-2", StringComparison.OrdinalIgnoreCase)).ToList(),
                result.CreatedFiles);

            ExportFlashSubset(
                Path.Combine(targetFolder, "FM2_MissionBus"), "FM2",
                rawAx25Snap.Where(r => string.Equals(r.FlashSource, "FM-2", StringComparison.OrdinalIgnoreCase)).ToList(),
                hkSnap.Where(r => string.Equals(r.FlashSource, "FM-2", StringComparison.OrdinalIgnoreCase)).ToList(),
                camSnap.Where(r => string.Equals(r.FlashSource, "FM-2", StringComparison.OrdinalIgnoreCase)).ToList(),
                adcsSampleSnap.Where(r => string.Equals(r.FlashSource, "FM-2", StringComparison.OrdinalIgnoreCase)).ToList(),
                adcsPktSnap.Where(r => string.Equals(r.FlashSource, "FM-2", StringComparison.OrdinalIgnoreCase)).ToList(),
                epdmSampleSnap.Where(r => string.Equals(r.FlashSource, "FM-2", StringComparison.OrdinalIgnoreCase)).ToList(),
                epdmPktSnap.Where(r => string.Equals(r.FlashSource, "FM-2", StringComparison.OrdinalIgnoreCase)).ToList(),
                otherFlashSnap.Where(r => string.Equals(r.FlashSource, "FM-2", StringComparison.OrdinalIgnoreCase)).ToList(),
                result.CreatedFiles);

            if (!string.IsNullOrWhiteSpace(rawConsoleText))
            {
                string pLog = Path.Combine(targetFolder, "09_Raw_Terminal_Log.txt");
                File.WriteAllText(pLog, rawConsoleText, Encoding.UTF8);
                result.CreatedFiles.Add(pLog);
            }

            // Also auto-save/sync in the reference Storage/ folder structure:
            // LOG_DETAILS/<yyyyMMdd>/<ts>_LOG_raw.txt, CAM_DETAILS/<ts>_CAM_Data_Verification.xlsx + _cam_image.png,
            // MSN_LOG/<ts>_MSN_LOG_Data_Verification.xlsx, CW_DETAILS/<ts>_CW_Beacon_Data.xlsx
            try
            {
                string storageRoot = operationMain.ResolveStorageDir("");
                DateTime localStart = sessionStart.Kind == DateTimeKind.Utc ? sessionStart.ToLocalTime() : sessionStart;
                string ts = localStart.ToString("yyyyMMdd_HHmmss");
                string dateDir = localStart.ToString("yyyyMMdd");

                if (!string.IsNullOrWhiteSpace(rawConsoleText))
                {
                    string logDir = Path.Combine(storageRoot, "LOG_DETAILS", dateDir);
                    if (!Directory.Exists(logDir)) Directory.CreateDirectory(logDir);
                    string logFile = Path.Combine(logDir, ts + "_LOG_raw.txt");
                    string tmpLog = logFile + ".tmp";
                    File.WriteAllText(tmpLog, rawConsoleText, Encoding.UTF8);
                    if (File.Exists(logFile)) File.Delete(logFile);
                    File.Move(tmpLog, logFile);
                }

                if (camSnap.Count > 0)
                {
                    string camDir = Path.Combine(storageRoot, "CAM_DETAILS");
                    if (!Directory.Exists(camDir)) Directory.CreateDirectory(camDir);
                    string camXlsx = Path.Combine(camDir, ts + "_CAM_Data_Verification.xlsx");
                    byte[] camImg = ReassembleCameraBytes(camSnap);
                    WriteCameraExcel(camXlsx, camSnap, camLoss, camImg);
                    if (camImg != null && camImg.Length >= 4)
                    {
                        string camPng = Path.Combine(camDir, ts + "_cam_image.png");
                        SaveCameraImagePng(camPng, camImg);
                    }
                }

                if (cwSnap.Count > 0 || cwRawSnap.Count > 0)
                {
                    string cwDir = Path.Combine(storageRoot, "CW_DETAILS");
                    if (!Directory.Exists(cwDir)) Directory.CreateDirectory(cwDir);
                    string cwXlsx = Path.Combine(cwDir, ts + "_CW_Beacon_Data.xlsx");
                    WriteCwBeaconExcel(cwXlsx, cwSnap, cwRawSnap);
                }

                var msnLogPkts = otherFlashSnap.Where(p =>
                    string.Equals(p.Mission, "CAM_LOG", StringComparison.OrdinalIgnoreCase) ||
                    (p.FlashAddr >= 0x06400000UL && p.FlashAddr < 0x06800000UL) ||
                    (p.RawBytes != null && p.RawBytes.Length >= 2 && p.RawBytes[0] == 0xCA && p.RawBytes[1] == 0xD8)).ToList();

                // Also check if CA D8 ... CA D9 camera log arrived as camera chunks (e.g. via 0xCB)
                var camLogFromCamChunks = new List<byte>();
                foreach (var ch in camSnap)
                {
                    if (ch.RawBytes != null && ch.RawBytes.Length > 0)
                    {
                        if (camLogFromCamChunks.Count > 0 || (ch.RawBytes.Length >= 2 && ch.RawBytes[0] == 0xCA && ch.RawBytes[1] == 0xD8))
                            camLogFromCamChunks.AddRange(ch.RawBytes);
                    }
                }
                if (camLogFromCamChunks.Count == 0 && msnLogPkts.Count > 0)
                {
                    foreach (var mp in msnLogPkts)
                    {
                        if (mp.RawBytes != null && mp.RawBytes.Length > 0)
                            camLogFromCamChunks.AddRange(mp.RawBytes);
                    }
                }
                if (camLogFromCamChunks.Count >= 4)
                {
                    var decLog = DecodeCamLogPayload(camLogFromCamChunks.ToArray());
                    if (decLog != null && decLog.HasValidFrame)
                    {
                        string camLogDir = Path.Combine(storageRoot, "CAM_DETAILS", "CAM_LOGS");
                        if (!Directory.Exists(camLogDir)) Directory.CreateDirectory(camLogDir);
                        string camLogTxt = Path.Combine(camLogDir, ts + "_CAM_LOG_Decoded.txt");
                        string camLogXlsx = Path.Combine(camLogDir, ts + "_CAM_LOG_Data_Verification.xlsx");
                        WriteDecodedCamLogText(camLogTxt, decLog, camLogFromCamChunks.ToArray());
                        WriteDecodedCamLogExcel(camLogXlsx, decLog, camLogFromCamChunks.ToArray());
                    }
                }

                if (msnLogPkts.Count > 0)
                {
                    string msnLogDir = Path.Combine(storageRoot, "MSN_LOG");
                    if (!Directory.Exists(msnLogDir)) Directory.CreateDirectory(msnLogDir);
                    string msnLogXlsx = Path.Combine(msnLogDir, ts + "_MSN_LOG_Data_Verification.xlsx");
                    WriteMsnLogExcel(msnLogXlsx, msnLogPkts);
                }
            }
            catch { }

            return result;
        }

        private static void ExportFlashSubset(
            string subFolder, string prefix,
            List<RawAx25FrameRecord> ax25,
            List<HkTelemetryRecord> hk,
            List<CameraChunkRecord> cam,
            List<AdcsSampleRecord> adcsSamples,
            List<FlashChunkRecord> adcsPkts,
            List<EpdmSampleRecord> epdmSamples,
            List<FlashChunkRecord> epdmPkts,
            List<FlashChunkRecord> otherPkts,
            List<string> createdFiles)
        {
            if (!Directory.Exists(subFolder))
            {
                Directory.CreateDirectory(subFolder);
            }

            var hkLoss = ComputeHkLossStats(hk);
            var camLoss = ComputeIndexedLossWithAddresses("CAMERA_" + prefix, cam.Select(c => Tuple.Create(c.PktNum, c.TotalPkts, c.FlashAddr)));
            var adcsLoss = ComputeIndexedLossWithAddresses("ADCS_" + prefix, adcsPkts.Select(p => Tuple.Create(p.PktNum, p.TotalPkts, p.FlashAddr)));
            var adcsSampleLoss = ComputeAdcsSampleLossStats(adcsSamples);
            var epdmLoss = ComputeIndexedLossWithAddresses("EPDM_" + prefix, epdmPkts.Select(p => Tuple.Create(p.PktNum, p.TotalPkts, p.FlashAddr)));
            var otherLoss = ComputeIndexedLossWithAddresses("Other_" + prefix, otherPkts.Select(p => Tuple.Create(p.PktNum, p.TotalPkts, p.FlashAddr)));

            string pAx = Path.Combine(subFolder, $"{prefix}_Raw_AX25_Packets.xlsx");
            WriteRawAx25Excel(pAx, ax25, hkLoss, camLoss, adcsLoss, epdmLoss);
            createdFiles.Add(pAx);

            string pHk = Path.Combine(subFolder, $"{prefix}_HK1_HK2_Telemetry.xlsx");
            WriteHkExcel(pHk, hk, hkLoss);
            createdFiles.Add(pHk);

            string pCam = Path.Combine(subFolder, $"{prefix}_Camera_Data.xlsx");
            byte[] camImg = ReassembleCameraBytes(cam);
            WriteCameraExcel(pCam, cam, camLoss, camImg);
            createdFiles.Add(pCam);

            if (camImg != null && camImg.Length >= 4)
            {
                string ext = (camImg[0] == 0xFF && camImg[1] == 0xD8) ? ".jpg" : ".bin";
                string pImg = Path.Combine(subFolder, $"{prefix}_Camera_Image" + ext);
                File.WriteAllBytes(pImg, camImg);
                createdFiles.Add(pImg);
            }

            string pAdcs = Path.Combine(subFolder, $"{prefix}_ADCS_Data.xlsx");
            WriteAdcsExcel(pAdcs, adcsSamples, adcsPkts, adcsLoss, adcsSampleLoss);
            createdFiles.Add(pAdcs);

            string pEpdm = Path.Combine(subFolder, $"{prefix}_EPDM_Data.xlsx");
            WriteEpdmExcel(pEpdm, epdmSamples, epdmPkts, epdmLoss);
            createdFiles.Add(pEpdm);

            if (otherPkts.Count > 0)
            {
                string pOther = Path.Combine(subFolder, $"{prefix}_Other_Flash_Data.xlsx");
                WriteOtherFlashExcel(pOther, otherPkts, otherLoss);
                createdFiles.Add(pOther);
            }
        }

        // ====================================================================
        // INDIVIDUAL EXCEL WORKBOOK WRITERS (also reusable by parser dialogs!)
        // ====================================================================

        private static void SavePackageSafe(ExcelPackage pkg, string path)
        {
            string tmp = path + ".tmp";
            if (File.Exists(tmp)) File.Delete(tmp);
            pkg.SaveAs(new FileInfo(tmp));
            if (File.Exists(path)) File.Delete(path);
            File.Move(tmp, path);
        }

        public static void StyleHeaderRow(ExcelWorksheet ws, int colCount, Color bgColor)
        {
            for (int c = 1; c <= colCount; c++)
            {
                var cell = ws.Cells[1, c];
                cell.Style.Font.Bold = true;
                cell.Style.Font.Color.SetColor(Color.White);
                cell.Style.Fill.PatternType = ExcelFillStyle.Solid;
                cell.Style.Fill.BackgroundColor.SetColor(bgColor);
                cell.Style.HorizontalAlignment = ExcelHorizontalAlignment.Center;
                cell.Style.VerticalAlignment = ExcelVerticalAlignment.Center;
            }
            ws.View.FreezePanes(2, 1);
        }

        public static void ApplyBordersAndAutoFit(ExcelWorksheet ws, int maxColWidth = 60)
        {
            if (ws.Dimension == null) return;
            var range = ws.Cells[1, 1, ws.Dimension.End.Row, ws.Dimension.End.Column];
            range.Style.Border.Top.Style = ExcelBorderStyle.Thin;
            range.Style.Border.Left.Style = ExcelBorderStyle.Thin;
            range.Style.Border.Right.Style = ExcelBorderStyle.Thin;
            range.Style.Border.Bottom.Style = ExcelBorderStyle.Thin;
            range.Style.Border.Top.Color.SetColor(Color.FromArgb(203, 213, 225));
            range.Style.Border.Left.Color.SetColor(Color.FromArgb(203, 213, 225));
            range.Style.Border.Right.Color.SetColor(Color.FromArgb(203, 213, 225));
            range.Style.Border.Bottom.Color.SetColor(Color.FromArgb(203, 213, 225));
            ws.Cells[ws.Dimension.Address].AutoFitColumns(10, maxColWidth);
        }

        private static void WriteLossStatsTable(ExcelWorksheet ws, int startRow, IEnumerable<PacketLossStats> rows)
        {
            string[] hdrs = { "Stream", "Total Received", "Unique Received", "Duplicates", "Expected Total", "Missing / Lost", "Packet Loss (%)", "Missing Packet / Seq Numbers & Flash Addresses" };
            for (int c = 0; c < hdrs.Length; c++)
            {
                ws.Cells[startRow, c + 1].Value = hdrs[c];
                ws.Cells[startRow, c + 1].Style.Font.Bold = true;
                ws.Cells[startRow, c + 1].Style.Fill.PatternType = ExcelFillStyle.Solid;
                ws.Cells[startRow, c + 1].Style.Fill.BackgroundColor.SetColor(Color.FromArgb(30, 58, 138));
                ws.Cells[startRow, c + 1].Style.Font.Color.SetColor(Color.White);
            }
            int r = startRow + 1;
            foreach (var st in rows)
            {
                ws.Cells[r, 1].Value = st.StreamName;
                ws.Cells[r, 2].Value = st.ReceivedTotal;
                ws.Cells[r, 3].Value = st.UniqueReceived;
                ws.Cells[r, 4].Value = st.Duplicates;
                ws.Cells[r, 5].Value = st.ExpectedTotal;
                ws.Cells[r, 6].Value = st.MissingCount;
                ws.Cells[r, 7].Value = st.LossPercent;
                ws.Cells[r, 7].Style.Numberformat.Format = "0.00";
                ws.Cells[r, 8].Value = st.MissingList ?? "None";
                if (st.MissingCount > 0)
                {
                    ws.Cells[r, 6, r, 7].Style.Fill.PatternType = ExcelFillStyle.Solid;
                    ws.Cells[r, 6, r, 7].Style.Fill.BackgroundColor.SetColor(Color.FromArgb(254, 226, 226));
                    ws.Cells[r, 6, r, 7].Style.Font.Bold = true;
                }
                r++;
            }
        }

        private static void WriteMissingAddressesSheet(ExcelWorksheet ws, IEnumerable<MissingPacketEntry> entries)
        {
            string[] hdrs = {
                "SN", "Stream", "Partition", "Transfer #", "Missed Packet #", "Total Expected",
                "Missing Flash Addr (Hex)", "GS Addr Box (8-Hex)", "Skip Packets (from Base)",
                "Relative Offset (Hex)", "Consecutive Missing Pkts", "Status"
            };
            for (int c = 0; c < hdrs.Length; c++) ws.Cells[1, c + 1].Value = hdrs[c];
            StyleHeaderRow(ws, hdrs.Length, Color.FromArgb(185, 28, 28));

            int r = 2;
            if (entries != null)
            {
                foreach (var e in entries)
                {
                    ws.Cells[r, 1].Value = r - 1;
                    ws.Cells[r, 2].Value = e.StreamName ?? "";
                    ws.Cells[r, 3].Value = e.PartitionName ?? "";
                    ws.Cells[r, 4].Value = e.TransferNumber;
                    ws.Cells[r, 5].Value = e.PacketNumber;
                    ws.Cells[r, 6].Value = e.TotalExpected;
                    ws.Cells[r, 7].Value = $"0x{e.FlashAddress:X8}";
                    ws.Cells[r, 8].Value = $"{e.FlashAddress:X8}";
                    ws.Cells[r, 9].Value = e.SkipFromPartitionBase;
                    ws.Cells[r, 10].Value = $"0x{e.RelativeOffset:X6}";
                    ws.Cells[r, 11].Value = e.ContiguousRunLength;
                    ws.Cells[r, 12].Value = e.Status ?? "MISSING";
                    if (string.Equals(e.Status, "MISSING", StringComparison.OrdinalIgnoreCase))
                    {
                        ws.Cells[r, 5, r, 9].Style.Fill.PatternType = ExcelFillStyle.Solid;
                        ws.Cells[r, 5, r, 9].Style.Fill.BackgroundColor.SetColor(Color.FromArgb(254, 226, 226));
                        ws.Cells[r, 7, r, 8].Style.Font.Bold = true;
                    }
                    else
                    {
                        ws.Cells[r, 12].Style.Fill.PatternType = ExcelFillStyle.Solid;
                        ws.Cells[r, 12].Style.Fill.BackgroundColor.SetColor(Color.FromArgb(220, 252, 231));
                    }
                    r++;
                }
            }
            ApplyBordersAndAutoFit(ws, 45);
        }

        private static void WriteSessionSummaryExcel(
            string path, DateTime sessionStart,
            List<RawAx25FrameRecord> ax25, List<CwBeaconRecord> cw,
            PacketLossStats hkLoss, PacketLossStats camLoss,
            PacketLossStats adcsLoss, PacketLossStats adcsSampleLoss,
            PacketLossStats epdmLoss, int epdmSampleCount,
            PacketLossStats otherFlashLoss,
            List<LinkEventRecord> links)
        {
            using (var pkg = new ExcelPackage())
            {
                var ws = pkg.Workbook.Worksheets.Add("Packet_Loss_Summary");
                ws.Cells[1, 1].Value = "S2S-2 / NEPSAT Ground Station — Session & Packet Loss Report";
                ws.Cells[1, 1, 1, 8].Merge = true;
                ws.Cells[1, 1].Style.Font.Bold = true;
                ws.Cells[1, 1].Style.Font.Size = 13;
                ws.Cells[1, 1].Style.Fill.PatternType = ExcelFillStyle.Solid;
                ws.Cells[1, 1].Style.Fill.BackgroundColor.SetColor(Color.FromArgb(15, 23, 42));
                ws.Cells[1, 1].Style.Font.Color.SetColor(Color.White);

                ws.Cells[2, 1].Value = "Session Start (UTC)";
                ws.Cells[2, 2].Value = sessionStart.ToString("yyyy-MM-dd HH:mm:ss");
                ws.Cells[2, 3].Value = "Export Time (UTC)";
                ws.Cells[2, 4].Value = DateTime.UtcNow.ToString("yyyy-MM-dd HH:mm:ss");

                int axOk = ax25.Count(f => f.CrcOk);
                int axFail = ax25.Count(f => !f.CrcOk);
                var ax25Loss = new PacketLossStats
                {
                    StreamName = "Raw_AX25_G3RUH (CRC)",
                    ReceivedTotal = ax25.Count,
                    UniqueReceived = axOk,
                    Duplicates = 0,
                    ExpectedTotal = ax25.Count,
                    MissingCount = axFail,
                    LossPercent = ax25.Count > 0 ? Math.Round(100.0 * axFail / ax25.Count, 2) : 0.0,
                    MissingList = axFail > 0 ? $"{axFail} CRC-failed frame(s)" : "None"
                };

                var cwLoss = new PacketLossStats
                {
                    StreamName = "CW_Beacons",
                    ReceivedTotal = cw.Count,
                    UniqueReceived = cw.Count(c => c.CompleteOk),
                    Duplicates = 0,
                    ExpectedTotal = cw.Count,
                    MissingCount = cw.Count(c => !c.CompleteOk),
                    LossPercent = cw.Count > 0 ? Math.Round(100.0 * cw.Count(c => !c.CompleteOk) / cw.Count, 2) : 0.0,
                    MissingList = cw.Count(c => !c.CompleteOk) > 0 ? $"{cw.Count(c => !c.CompleteOk)} incomplete CW line(s)" : "None"
                };

                var epdmSampleRow = new PacketLossStats
                {
                    StreamName = "EPDM_Decoded_Samples",
                    ReceivedTotal = epdmSampleCount,
                    UniqueReceived = epdmSampleCount,
                    Duplicates = 0,
                    ExpectedTotal = epdmSampleCount,
                    MissingCount = 0,
                    LossPercent = 0.0,
                    MissingList = "See EPDM_Flash_Packets above"
                };

                var summaryRows = new List<PacketLossStats> { ax25Loss, cwLoss, hkLoss, camLoss, adcsLoss, adcsSampleLoss, epdmLoss, epdmSampleRow };
                if (otherFlashLoss != null && otherFlashLoss.ReceivedTotal > 0)
                {
                    summaryRows.Add(otherFlashLoss);
                }
                WriteLossStatsTable(ws, 4, summaryRows);
                ApplyBordersAndAutoFit(ws, 85);

                var allMissingEntries = new List<MissingPacketEntry>();
                if (camLoss?.MissingEntries != null) allMissingEntries.AddRange(camLoss.MissingEntries);
                if (adcsLoss?.MissingEntries != null) allMissingEntries.AddRange(adcsLoss.MissingEntries);
                if (epdmLoss?.MissingEntries != null) allMissingEntries.AddRange(epdmLoss.MissingEntries);
                if (otherFlashLoss?.MissingEntries != null) allMissingEntries.AddRange(otherFlashLoss.MissingEntries);

                var wsMiss = pkg.Workbook.Worksheets.Add("Missing_Packets_With_Address");
                WriteMissingAddressesSheet(wsMiss, allMissingEntries);

                var wsLink = pkg.Workbook.Worksheets.Add("Link_Events_Ping_ACK");
                string[] lHdrs = { "SN", "Timestamp (UTC)", "Elapsed (s)", "Event Type", "RSSI (dBm)", "Details" };
                for (int c = 0; c < lHdrs.Length; c++) wsLink.Cells[1, c + 1].Value = lHdrs[c];
                StyleHeaderRow(wsLink, lHdrs.Length, Color.FromArgb(30, 58, 138));
                int lr = 2;
                foreach (var ev in links)
                {
                    wsLink.Cells[lr, 1].Value = ev.Index;
                    wsLink.Cells[lr, 2].Value = ev.TimestampUtc.ToString("yyyy-MM-dd HH:mm:ss.fff");
                    wsLink.Cells[lr, 3].Value = ev.ElapsedSec;
                    wsLink.Cells[lr, 4].Value = ev.EventType;
                    if (ev.RssiDbm.HasValue) wsLink.Cells[lr, 5].Value = ev.RssiDbm.Value;
                    wsLink.Cells[lr, 6].Value = ev.Details;
                    lr++;
                }
                ApplyBordersAndAutoFit(wsLink);

                SavePackageSafe(pkg, path);
            }
        }

        public static void WriteRawAx25Excel(
            string path,
            List<RawAx25FrameRecord> frames,
            PacketLossStats hkLoss, PacketLossStats camLoss,
            PacketLossStats adcsLoss, PacketLossStats epdmLoss)
        {
            using (var pkg = new ExcelPackage())
            {
                var ws = pkg.Workbook.Worksheets.Add("AX25_Full_Decoded");
                string[] hdrs = {
                    "Frame #", "Timestamp (UTC)", "Elapsed (s)", "Source Link", "Flash Source",
                    "Dest Callsign", "Dest SSID", "Src Callsign", "Src SSID",
                    "Control", "PID", "FCS Rx", "FCS Calc", "CRC Status",
                    "RSSI (dBm)", "SNR (dB)", "Category", "Stream",
                    "Pkt / Seq #", "Total Expected", "Flash Addr (Hex)", "Seq Gap / Lost",
                    "AX.25 Frame Len (B)", "Payload Len (B)",
                    "Raw Received G3RUH Packet (Hex)",
                    "Full Decoded G3RUH AX.25 Frame (Hex: 7E..7E)",
                    "Payload Only (Hex)", "Payload ASCII / Summary"
                };
                for (int c = 0; c < hdrs.Length; c++) ws.Cells[1, c + 1].Value = hdrs[c];
                StyleHeaderRow(ws, hdrs.Length, Color.FromArgb(15, 23, 42));

                int r = 2;
                foreach (var f in frames)
                {
                    ws.Cells[r, 1].Value = f.FrameIndex;
                    ws.Cells[r, 2].Value = f.TimestampUtc.ToString("yyyy-MM-dd HH:mm:ss.fff");
                    ws.Cells[r, 3].Value = f.ElapsedSec;
                    ws.Cells[r, 4].Value = f.SourceLink ?? "";
                    ws.Cells[r, 5].Value = f.FlashSource ?? "";
                    ws.Cells[r, 6].Value = f.DestCall ?? "";
                    ws.Cells[r, 7].Value = f.DestSsid;
                    ws.Cells[r, 8].Value = f.SrcCall ?? "";
                    ws.Cells[r, 9].Value = f.SrcSsid;
                    ws.Cells[r, 10].Value = $"0x{f.Control:X2}";
                    ws.Cells[r, 11].Value = $"0x{f.Pid:X2}";
                    ws.Cells[r, 12].Value = $"0x{f.FcsRx:X4}";
                    ws.Cells[r, 13].Value = $"0x{f.FcsCalc:X4}";
                    ws.Cells[r, 14].Value = f.CrcOk ? "OK" : "CRC_FAIL";
                    if (!f.CrcOk)
                    {
                        ws.Cells[r, 14].Style.Fill.PatternType = ExcelFillStyle.Solid;
                        ws.Cells[r, 14].Style.Fill.BackgroundColor.SetColor(Color.FromArgb(254, 202, 202));
                        ws.Cells[r, 14].Style.Font.Bold = true;
                    }
                    if (f.RssiDbm.HasValue) ws.Cells[r, 15].Value = f.RssiDbm.Value;
                    if (f.SnrDb.HasValue) ws.Cells[r, 16].Value = f.SnrDb.Value;
                    ws.Cells[r, 17].Value = f.Category ?? "";
                    ws.Cells[r, 18].Value = f.StreamName ?? "";
                    if (f.PktNum.HasValue) ws.Cells[r, 19].Value = f.PktNum.Value;
                    if (f.TotalPkts.HasValue) ws.Cells[r, 20].Value = f.TotalPkts.Value;
                    if (f.FlashAddr.HasValue) ws.Cells[r, 21].Value = $"0x{f.FlashAddr.Value:X8}";
                    ws.Cells[r, 22].Value = f.SeqGapLost;
                    if (f.SeqGapLost > 0)
                    {
                        ws.Cells[r, 22].Style.Fill.PatternType = ExcelFillStyle.Solid;
                        ws.Cells[r, 22].Style.Fill.BackgroundColor.SetColor(Color.FromArgb(254, 240, 138));
                        ws.Cells[r, 22].Style.Font.Bold = true;
                    }
                    ws.Cells[r, 23].Value = f.FullFrameLen;
                    ws.Cells[r, 24].Value = f.PayloadLen;
                    ws.Cells[r, 25].Value = f.RawOnAirHex ?? "";
                    ws.Cells[r, 26].Value = f.FullAx25Hex ?? "";
                    ws.Cells[r, 27].Value = f.PayloadHex ?? "";
                    ws.Cells[r, 28].Value = f.PayloadText ?? "";
                    r++;
                }
                ApplyBordersAndAutoFit(ws, 85);

                // Sheet 2: Packet Loss & Category Stats
                var wsStat = pkg.Workbook.Worksheets.Add("Packet_Loss_Stats");
                int okCnt = frames.Count(f => f.CrcOk);
                int failCnt = frames.Count(f => !f.CrcOk);
                var crcStat = new PacketLossStats
                {
                    StreamName = "All_G3RUH_AX25_Frames",
                    ReceivedTotal = frames.Count,
                    UniqueReceived = okCnt,
                    Duplicates = 0,
                    ExpectedTotal = frames.Count,
                    MissingCount = failCnt,
                    LossPercent = frames.Count > 0 ? Math.Round(100.0 * failCnt / frames.Count, 2) : 0.0,
                    MissingList = failCnt > 0 ? $"{failCnt} CRC mismatch frame(s)" : "None"
                };
                WriteLossStatsTable(wsStat, 1, new[] { crcStat, hkLoss, camLoss, adcsLoss, epdmLoss });
                ApplyBordersAndAutoFit(wsStat);

                SavePackageSafe(pkg, path);
            }
        }

        public static void WriteRawHexPacketsText(string path, List<RawAx25FrameRecord> frames)
        {
            var sb = new StringBuilder();
            sb.AppendLine("# Ground Station Received Raw G3RUH & Decoded AX.25 Hex Packets");
            sb.AppendLine($"# Exported UTC: {DateTime.UtcNow:yyyy-MM-dd HH:mm:ss} | Total Frames: {frames.Count}");
            sb.AppendLine();

            foreach (var f in frames)
            {
                string rssiStr = f.RssiDbm.HasValue ? $" RSSI={f.RssiDbm.Value}dBm" : "";
                string snrStr = f.SnrDb.HasValue ? $" SNR={f.SnrDb.Value}dB" : "";
                sb.AppendLine($"# Frame #{f.FrameIndex} | {f.TimestampUtc:yyyy-MM-dd HH:mm:ss.fff} UTC | {f.SourceLink} | {f.SrcCall}-{f.SrcSsid} -> {f.DestCall}-{f.DestSsid} | {f.Category} | CRC={(f.CrcOk ? "OK" : "FAIL")}{rssiStr}{snrStr}");

                if (!string.IsNullOrWhiteSpace(f.RawOnAirHex))
                {
                    sb.AppendLine($"# Raw Received G3RUH On-Air Hex:");
                    sb.AppendLine(f.RawOnAirHex.ToLowerInvariant());
                }

                if (!string.IsNullOrWhiteSpace(f.FullAx25Hex))
                {
                    string hex = f.FullAx25Hex.Trim().ToLowerInvariant();
                    string body = hex;
                    if (body.StartsWith("7e ")) body = body.Substring(3).Trim();
                    if (body.EndsWith(" 7e")) body = body.Substring(0, body.Length - 3).Trim();
                    sb.AppendLine("7e ");
                    sb.AppendLine(body + " ");
                    sb.AppendLine("7e ");
                }

                if (!string.IsNullOrWhiteSpace(f.PayloadText))
                {
                    sb.AppendLine($"# Decoded Summary/ASCII: {f.PayloadText}");
                }
                sb.AppendLine();
            }

            string tmp = path + ".tmp";
            File.WriteAllText(tmp, sb.ToString(), Encoding.UTF8);
            if (File.Exists(path)) File.Delete(path);
            File.Move(tmp, path);
        }

        public static void WriteCwBeaconExcel(string path, List<CwBeaconRecord> beacons, List<string> rawLogs)
        {
            using (var pkg = new ExcelPackage())
            {
                // Sheet 1: Raw_Data (matches reference Beacon_details.xlsx order)
                var wsRef = pkg.Workbook.Worksheets.Add("Raw_Data");
                string[] refHdrs = { "SN", "Date", "Time", "Raw Data", "Beacon Type" };
                for (int c = 0; c < refHdrs.Length; c++) wsRef.Cells[1, c + 1].Value = refHdrs[c];
                StyleHeaderRow(wsRef, refHdrs.Length, Color.FromArgb(21, 128, 61));
                int rRef = 2;
                foreach (var b in beacons)
                {
                    DateTime bLocal = b.TimestampUtc.Kind == DateTimeKind.Utc ? b.TimestampUtc.ToLocalTime() : b.TimestampUtc;
                    wsRef.Cells[rRef, 1].Value = b.Index.ToString("D2");
                    wsRef.Cells[rRef, 2].Value = bLocal.ToString("yyyy-MM-dd");
                    wsRef.Cells[rRef, 3].Value = bLocal.ToString("HH:mm:ss");
                    wsRef.Cells[rRef, 4].Value = b.RawText ?? "";
                    wsRef.Cells[rRef, 5].Value = b.CwType ?? "";
                    rRef++;
                }
                ApplyBordersAndAutoFit(wsRef, 100);

                var ws = pkg.Workbook.Worksheets.Add("CW_Beacon_Telemetry");
                string[] hdrs = {
                    "SN", "Timestamp (Local)", "Elapsed (s)", "Interval (s)", "CW Type",
                    "Callsign OK", "Complete OK", "RSSI (dBm)",
                    "Bat Voltage (V)", "Solar Voltage (V)",
                    "Antenna Temp (C)", "Battery Temp (C)", "BPB Temp (C)",
                    "3V3 Current (A)", "Solar Current (A)", "Battery Current (A)",
                    "Flag1", "Flag2", "Decoded CW Beacon Text"
                };
                for (int c = 0; c < hdrs.Length; c++) ws.Cells[1, c + 1].Value = hdrs[c];
                StyleHeaderRow(ws, hdrs.Length, Color.FromArgb(21, 128, 61));

                int r = 2;
                foreach (var b in beacons)
                {
                    DateTime bLocal = b.TimestampUtc.Kind == DateTimeKind.Utc ? b.TimestampUtc.ToLocalTime() : b.TimestampUtc;
                    ws.Cells[r, 1].Value = b.Index;
                    ws.Cells[r, 2].Value = bLocal.ToString("yyyy-MM-dd HH:mm:ss");
                    ws.Cells[r, 3].Value = b.ElapsedSec;
                    if (b.IntervalSec.HasValue) ws.Cells[r, 4].Value = b.IntervalSec.Value;
                    ws.Cells[r, 5].Value = b.CwType ?? "";
                    ws.Cells[r, 6].Value = b.CallsignOk ? "YES" : "NO";
                    ws.Cells[r, 7].Value = b.CompleteOk ? "YES" : "PARTIAL";
                    if (b.RssiDbm.HasValue) ws.Cells[r, 8].Value = b.RssiDbm.Value;
                    if (b.BatV.HasValue) ws.Cells[r, 9].Value = b.BatV.Value;
                    if (b.SolV.HasValue) ws.Cells[r, 10].Value = b.SolV.Value;
                    if (b.AntT.HasValue) ws.Cells[r, 11].Value = b.AntT.Value;
                    if (b.BatT.HasValue) ws.Cells[r, 12].Value = b.BatT.Value;
                    if (b.BpbT.HasValue) ws.Cells[r, 13].Value = b.BpbT.Value;
                    if (b.I3V3.HasValue) ws.Cells[r, 14].Value = b.I3V3.Value;
                    if (b.SolI.HasValue) ws.Cells[r, 15].Value = b.SolI.Value;
                    if (b.BatI.HasValue) ws.Cells[r, 16].Value = b.BatI.Value;
                    if (b.Flag1.HasValue) ws.Cells[r, 17].Value = b.Flag1.Value;
                    if (b.Flag2.HasValue) ws.Cells[r, 18].Value = b.Flag2.Value;
                    ws.Cells[r, 19].Value = b.RawText ?? "";
                    r++;
                }
                ApplyBordersAndAutoFit(ws);

                var wsRaw = pkg.Workbook.Worksheets.Add("CW_Raw_Log");
                wsRaw.Cells[1, 1].Value = "SN";
                wsRaw.Cells[1, 2].Value = "Raw CW Serial / Decoder Log";
                StyleHeaderRow(wsRaw, 2, Color.FromArgb(51, 65, 85));
                int rr = 2;
                if (rawLogs != null)
                {
                    foreach (var line in rawLogs)
                    {
                        wsRaw.Cells[rr, 1].Value = rr - 1;
                        wsRaw.Cells[rr, 2].Value = line;
                        rr++;
                    }
                }
                ApplyBordersAndAutoFit(wsRaw, 100);

                SavePackageSafe(pkg, path);
            }
        }

        public static void WriteHkExcel(string path, List<HkTelemetryRecord> records, PacketLossStats loss)
        {
            using (var pkg = new ExcelPackage())
            {
                var ws = pkg.Workbook.Worksheets.Add("HK1_Telemetry");
                string[] hdrs = {
                    "SN", "Timestamp (UTC)", "Elapsed (s)", "Flash Source", "Call Sign",
                    "Seq #", "Expected Seq", "Lost Before", "Packet Loss Status",
                    "Pkt Time (ms)", "Total Sent", "RSSI (dBm)",
                    "Bat Voltage (V)", "Solar Voltage (V)", "Bus Voltage (V)",
                    "SP5 (V)", "SP4 (V)", "SP3 (V)", "SP1 (V)", "SP2 (V)",
                    "Antenna Temp (C)", "Battery Temp (C)", "BPB Temp (C)",
                    "Unreg Current (A)", "3V3 Current (A)", "5V Current (A)", "Battery Current (A)",
                    "SP1 Current (A)", "SP2 Current (A)", "SP3 Current (A)", "SP4 Current (A)", "SP5 Current (A)", "Bus Current (A)",
                    "Flag1", "Flag2",
                    "Gyro X (dps)", "Gyro Y (dps)", "Gyro Z (dps)",
                    "Mag X (uT)", "Mag Y (uT)", "Mag Z (uT)", "Mag |B| (uT)",
                    "Footer1 (AA55)", "Footer2 (BB66)", "EndFooter (AACC)", "All Footers OK", "CRC-16",
                    "Raw Hex (128B)", "Full AX.25 Packet (7E..7E)"
                };
                for (int c = 0; c < hdrs.Length; c++) ws.Cells[1, c + 1].Value = hdrs[c];
                StyleHeaderRow(ws, hdrs.Length, Color.FromArgb(29, 78, 216));

                var wsHk2 = pkg.Workbook.Worksheets.Add("HK2_IMU_Telemetry");
                string[] hk2Hdrs = {
                    "SN", "Timestamp (UTC)", "Elapsed (s)", "Flash Source", "Call Sign",
                    "Seq #", "Expected Seq", "Lost Before", "Packet Loss Status",
                    "Pkt Time (ms)", "Total Sent", "RSSI (dBm)",
                    "Gyro X (dps)", "Gyro Y (dps)", "Gyro Z (dps)",
                    "Mag X (uT)", "Mag Y (uT)", "Mag Z (uT)", "Mag |B| (uT)",
                    "Footer2 (BB66)", "EndFooter (AACC)", "CRC-16",
                    "Raw Hex (128B)", "Full AX.25 Packet (7E..7E)"
                };
                for (int c = 0; c < hk2Hdrs.Length; c++) wsHk2.Cells[1, c + 1].Value = hk2Hdrs[c];
                StyleHeaderRow(wsHk2, hk2Hdrs.Length, Color.FromArgb(14, 116, 144));

                var wsRaw = pkg.Workbook.Worksheets.Add("HK_Raw_128B");
                wsRaw.Cells[1, 1].Value = "SN";
                wsRaw.Cells[1, 2].Value = "Timestamp (UTC)";
                wsRaw.Cells[1, 3].Value = "Flash Source";
                wsRaw.Cells[1, 4].Value = "Call Sign";
                wsRaw.Cells[1, 5].Value = "HK Type";
                wsRaw.Cells[1, 6].Value = "Seq #";
                wsRaw.Cells[1, 7].Value = "Raw Data (128 Bytes Hex)";
                wsRaw.Cells[1, 8].Value = "Full Decoded AX.25 Frame (Hex: 7E..7E)";
                StyleHeaderRow(wsRaw, 8, Color.FromArgb(51, 65, 85));

                int r1 = 2;
                int r2 = 2;
                int rRaw = 2;
                foreach (var rec in records)
                {
                    var p = rec.Packet;
                    if (p == null) continue;
                    string flashSrc = !string.IsNullOrEmpty(rec.FlashSource) ? rec.FlashSource : (p.FlashSource ?? "FM-1");
                    string callSign = !string.IsNullOrEmpty(rec.CallSign) ? rec.CallSign : (p.CallSign ?? "");
                    string fullAx25 = !string.IsNullOrEmpty(rec.FullAx25Hex) ? rec.FullAx25Hex : (p.FullAx25Hex ?? "");

                    if (p.IsHk2ImuOnly)
                    {
                        wsHk2.Cells[r2, 1].Value = r2 - 1;
                        wsHk2.Cells[r2, 2].Value = rec.TimestampUtc.ToString("yyyy-MM-dd HH:mm:ss.fff");
                        wsHk2.Cells[r2, 3].Value = rec.ElapsedSec;
                        wsHk2.Cells[r2, 4].Value = flashSrc;
                        wsHk2.Cells[r2, 5].Value = callSign;
                        wsHk2.Cells[r2, 6].Value = p.Seq;
                        if (rec.ExpectedSeq.HasValue) wsHk2.Cells[r2, 7].Value = rec.ExpectedSeq.Value;
                        wsHk2.Cells[r2, 8].Value = rec.LostBefore;
                        wsHk2.Cells[r2, 9].Value = rec.LossStatus ?? "OK";
                        if (rec.LostBefore > 0)
                        {
                            wsHk2.Cells[r2, 8, r2, 9].Style.Fill.PatternType = ExcelFillStyle.Solid;
                            wsHk2.Cells[r2, 8, r2, 9].Style.Fill.BackgroundColor.SetColor(Color.FromArgb(254, 226, 226));
                        }
                        wsHk2.Cells[r2, 10].Value = p.TimestampMs;
                        wsHk2.Cells[r2, 11].Value = p.TotalSent;
                        if (rec.RssiDbm.HasValue) wsHk2.Cells[r2, 12].Value = rec.RssiDbm.Value;
                        wsHk2.Cells[r2, 13].Value = p.GyroXDps;
                        wsHk2.Cells[r2, 14].Value = p.GyroYDps;
                        wsHk2.Cells[r2, 15].Value = p.GyroZDps;
                        wsHk2.Cells[r2, 16].Value = p.MagXUt;
                        wsHk2.Cells[r2, 17].Value = p.MagYUt;
                        wsHk2.Cells[r2, 18].Value = p.MagZUt;
                        wsHk2.Cells[r2, 19].Value = p.MagBUt;
                        wsHk2.Cells[r2, 20].Value = p.Footer2Ok ? "OK (0xBB66)" : $"BAD (0x{p.Footer2:X4})";
                        wsHk2.Cells[r2, 21].Value = p.EndFooterOk ? "OK (0xAACC)" : $"BAD (0x{p.EndFooter:X4})";
                        wsHk2.Cells[r2, 22].Value = $"0x{p.CRC16:X4}";
                        wsHk2.Cells[r2, 23].Value = p.RawHex;
                        wsHk2.Cells[r2, 24].Value = fullAx25;
                        r2++;
                    }
                    else
                    {
                        ws.Cells[r1, 1].Value = r1 - 1;
                        ws.Cells[r1, 2].Value = rec.TimestampUtc.ToString("yyyy-MM-dd HH:mm:ss.fff");
                        ws.Cells[r1, 3].Value = rec.ElapsedSec;
                        ws.Cells[r1, 4].Value = flashSrc;
                        ws.Cells[r1, 5].Value = callSign;
                        ws.Cells[r1, 6].Value = p.Seq;
                        if (rec.ExpectedSeq.HasValue) ws.Cells[r1, 7].Value = rec.ExpectedSeq.Value;
                        ws.Cells[r1, 8].Value = rec.LostBefore;
                        ws.Cells[r1, 9].Value = rec.LossStatus ?? "OK";
                        if (rec.LostBefore > 0)
                        {
                            ws.Cells[r1, 8, r1, 9].Style.Fill.PatternType = ExcelFillStyle.Solid;
                            ws.Cells[r1, 8, r1, 9].Style.Fill.BackgroundColor.SetColor(Color.FromArgb(254, 226, 226));
                        }
                        ws.Cells[r1, 10].Value = p.TimestampMs;
                        ws.Cells[r1, 11].Value = p.TotalSent;
                        if (rec.RssiDbm.HasValue) ws.Cells[r1, 12].Value = rec.RssiDbm.Value;

                        ws.Cells[r1, 13].Value = p.BatV;
                        ws.Cells[r1, 14].Value = p.SolV;
                        ws.Cells[r1, 15].Value = p.BusV;
                        ws.Cells[r1, 16].Value = p.SP5V;
                        ws.Cells[r1, 17].Value = p.SP4V;
                        ws.Cells[r1, 18].Value = p.SP3V;
                        ws.Cells[r1, 19].Value = p.SP1V;
                        ws.Cells[r1, 20].Value = p.SP2V;
                        ws.Cells[r1, 21].Value = p.AntT;
                        ws.Cells[r1, 22].Value = p.BatT;
                        ws.Cells[r1, 23].Value = p.BPBT;

                        ws.Cells[r1, 24].Value = p.UnregI;
                        ws.Cells[r1, 25].Value = p.I3V3;
                        ws.Cells[r1, 26].Value = p.I5V;
                        ws.Cells[r1, 27].Value = p.BatI;
                        ws.Cells[r1, 28].Value = p.SP1I;
                        ws.Cells[r1, 29].Value = p.SP2I;
                        ws.Cells[r1, 30].Value = p.SP3I;
                        ws.Cells[r1, 31].Value = p.SP4I;
                        ws.Cells[r1, 32].Value = p.SP5I;
                        ws.Cells[r1, 33].Value = p.BusI;

                        ws.Cells[r1, 34].Value = p.Flag1;
                        ws.Cells[r1, 35].Value = p.Flag2;

                        ws.Cells[r1, 36].Value = p.GyroXDps;
                        ws.Cells[r1, 37].Value = p.GyroYDps;
                        ws.Cells[r1, 38].Value = p.GyroZDps;
                        ws.Cells[r1, 39].Value = p.MagXUt;
                        ws.Cells[r1, 40].Value = p.MagYUt;
                        ws.Cells[r1, 41].Value = p.MagZUt;
                        ws.Cells[r1, 42].Value = p.MagBUt;

                        ws.Cells[r1, 43].Value = p.Footer1Ok ? "OK (0xAA55)" : $"BAD (0x{p.Footer1:X4})";
                        ws.Cells[r1, 44].Value = p.Footer2Ok ? "OK (0xBB66)" : $"BAD (0x{p.Footer2:X4})";
                        ws.Cells[r1, 45].Value = p.EndFooterOk ? "OK (0xAACC)" : $"BAD (0x{p.EndFooter:X4})";
                        ws.Cells[r1, 46].Value = p.IsAllValid ? "YES" : "NO";
                        ws.Cells[r1, 47].Value = $"0x{p.CRC16:X4}";
                        ws.Cells[r1, 48].Value = p.RawHex;
                        ws.Cells[r1, 49].Value = fullAx25;
                        r1++;
                    }

                    wsRaw.Cells[rRaw, 1].Value = rRaw - 1;
                    wsRaw.Cells[rRaw, 2].Value = rec.TimestampUtc.ToString("yyyy-MM-dd HH:mm:ss.fff");
                    wsRaw.Cells[rRaw, 3].Value = flashSrc;
                    wsRaw.Cells[rRaw, 4].Value = callSign;
                    wsRaw.Cells[rRaw, 5].Value = p.HkType ?? (p.IsHk2ImuOnly ? "HK2" : "HK1");
                    wsRaw.Cells[rRaw, 6].Value = p.Seq;
                    wsRaw.Cells[rRaw, 7].Value = p.RawHex;
                    wsRaw.Cells[rRaw, 8].Value = fullAx25;
                    rRaw++;
                }

                ApplyBordersAndAutoFit(ws);
                ApplyBordersAndAutoFit(wsHk2);
                ApplyBordersAndAutoFit(wsRaw, 90);

                var wsLoss = pkg.Workbook.Worksheets.Add("Packet_Loss_Summary");
                WriteLossStatsTable(wsLoss, 1, new[] { loss ?? ComputeHkLossStats(records) });
                ApplyBordersAndAutoFit(wsLoss);

                SavePackageSafe(pkg, path);
            }
        }

        public static void WriteCameraExcel(string path, List<CameraChunkRecord> chunks, PacketLossStats loss, byte[] reassembledImage = null)
        {
            using (var pkg = new ExcelPackage())
            {
                // Sheet 1: Data (matches reference CAM_Data_Verification.xlsx order & columns)
                var wsData = pkg.Workbook.Worksheets.Add("Data");
                string[] dataHdrs = { "Packet Type", "Packet Number", "Count Packet", "Raw Data" };
                for (int c = 0; c < dataHdrs.Length; c++) wsData.Cells[1, c + 1].Value = dataHdrs[c];
                StyleHeaderRow(wsData, dataHdrs.Length, Color.FromArgb(13, 148, 136));
                int dr = 2;
                foreach (var ch in chunks)
                {
                    wsData.Cells[dr, 1].Value = "0C";
                    wsData.Cells[dr, 2].Value = (ch.PktNum & 0xFF).ToString("X2");
                    wsData.Cells[dr, 3].Value = dr - 1;
                    wsData.Cells[dr, 4].Value = ch.RawHex ?? "";
                    dr++;
                }
                ApplyBordersAndAutoFit(wsData, 100);

                var ws = pkg.Workbook.Worksheets.Add("Camera_Chunks");
                string[] hdrs = {
                    "SN", "Timestamp (UTC)", "Elapsed (s)", "Flash Source", "Call Sign",
                    "Packet #", "Total Expected", "Lost Before", "Packet Loss Status",
                    "Flash Addr (Hex)", "Offset (Hex)", "Offset (Dec)",
                    "Data Len (B)", "Status Byte", "JPEG SOI", "JPEG EOI", "RSSI (dBm)",
                    "Raw Chunk Data (Hex)", "Full AX.25 Packet (7E..7E)"
                };
                for (int c = 0; c < hdrs.Length; c++) ws.Cells[1, c + 1].Value = hdrs[c];
                StyleHeaderRow(ws, hdrs.Length, Color.FromArgb(13, 148, 136));

                int r = 2;
                foreach (var ch in chunks)
                {
                    ulong fAddr = ch.FlashAddr != 0 ? ch.FlashAddr : ResolveCameraFlashAddress(ch.Offset, 0x04800000UL);
                    ws.Cells[r, 1].Value = r - 1;
                    ws.Cells[r, 2].Value = ch.TimestampUtc.ToString("yyyy-MM-dd HH:mm:ss.fff");
                    ws.Cells[r, 3].Value = ch.ElapsedSec;
                    ws.Cells[r, 4].Value = ch.FlashSource ?? "FM-1";
                    ws.Cells[r, 5].Value = ch.CallSign ?? "";
                    ws.Cells[r, 6].Value = ch.PktNum;
                    ws.Cells[r, 7].Value = ch.TotalPkts;
                    ws.Cells[r, 8].Value = ch.LostBefore;
                    ws.Cells[r, 9].Value = ch.LossStatus ?? "OK";
                    if (ch.LostBefore > 0)
                    {
                        ws.Cells[r, 8, r, 9].Style.Fill.PatternType = ExcelFillStyle.Solid;
                        ws.Cells[r, 8, r, 9].Style.Fill.BackgroundColor.SetColor(Color.FromArgb(254, 226, 226));
                    }
                    ws.Cells[r, 10].Value = $"0x{fAddr:X8}";
                    ws.Cells[r, 11].Value = $"0x{ch.Offset:X4}";
                    ws.Cells[r, 12].Value = ch.Offset;
                    ws.Cells[r, 13].Value = ch.DataLen;
                    ws.Cells[r, 14].Value = ch.Status;
                    ws.Cells[r, 15].Value = ch.HasSoi ? "YES (FFD8)" : "";
                    ws.Cells[r, 16].Value = ch.HasEoi ? "YES (FFD9)" : "";
                    if (ch.RssiDbm.HasValue) ws.Cells[r, 17].Value = ch.RssiDbm.Value;
                    ws.Cells[r, 18].Value = ch.RawHex ?? "";
                    ws.Cells[r, 19].Value = ch.FullAx25Hex ?? "";
                    r++;
                }
                ApplyBordersAndAutoFit(ws, 85);

                var wsLoss = pkg.Workbook.Worksheets.Add("Packet_Loss_Summary");
                var computed = loss ?? ComputeIndexedLossWithAddresses("CAMERA", chunks.Select(c => Tuple.Create(c.PktNum, c.TotalPkts, c.FlashAddr != 0 ? c.FlashAddr : ResolveCameraFlashAddress(c.Offset, 0x04800000UL))));
                WriteLossStatsTable(wsLoss, 1, new[] { computed });

                wsLoss.Cells[5, 1].Value = "Reassembled Image Bytes";
                wsLoss.Cells[5, 2].Value = reassembledImage != null ? reassembledImage.Length : 0;
                wsLoss.Cells[6, 1].Value = "JPEG SOI (FF D8) Found";
                wsLoss.Cells[6, 2].Value = chunks.Any(c => c.HasSoi) ? "YES" : "NO";
                wsLoss.Cells[7, 1].Value = "JPEG EOI (FF D9) Found";
                wsLoss.Cells[7, 2].Value = chunks.Any(c => c.HasEoi) ? "YES" : "NO";
                wsLoss.Cells[5, 1, 7, 1].Style.Font.Bold = true;
                ApplyBordersAndAutoFit(wsLoss, 85);

                var wsMiss = pkg.Workbook.Worksheets.Add("Missing_Packets_With_Address");
                WriteMissingAddressesSheet(wsMiss, computed.MissingEntries);

                SavePackageSafe(pkg, path);
            }
        }

        public static void WriteAdcsExcel(
            string path,
            List<AdcsSampleRecord> samples,
            List<FlashChunkRecord> packets,
            PacketLossStats pktLoss,
            PacketLossStats sampleLoss)
        {
            using (var pkg = new ExcelPackage())
            {
                var ws = pkg.Workbook.Worksheets.Add("ADCS_Gyro_Mag_Samples");
                string[] hdrs = {
                    "SN", "Timestamp (UTC)", "Elapsed (s)", "Flash Source", "Sample Seq #", "Seq Gap Lost",
                    "Gyro_X (dps)", "Gyro_Y (dps)", "Gyro_Z (dps)",
                    "Mag_X (uT)", "Mag_Y (uT)", "Mag_Z (uT)", "Mag_|B| (uT)",
                    "MTQ1 (uT)", "MTQ1 (%)", "MTQ2 (uT)", "MTQ2 (%)",
                    "Raw Sample Hex (24B)"
                };
                for (int c = 0; c < hdrs.Length; c++) ws.Cells[1, c + 1].Value = hdrs[c];
                StyleHeaderRow(ws, hdrs.Length, Color.FromArgb(37, 99, 235));

                int r = 2;
                foreach (var s in samples)
                {
                    ws.Cells[r, 1].Value = r - 1;
                    ws.Cells[r, 2].Value = s.TimestampUtc.ToString("yyyy-MM-dd HH:mm:ss.fff");
                    ws.Cells[r, 3].Value = s.ElapsedSec;
                    ws.Cells[r, 4].Value = s.FlashSource ?? "FM-1";
                    ws.Cells[r, 5].Value = s.Seq;
                    ws.Cells[r, 6].Value = s.SeqGapLost;
                    if (s.SeqGapLost > 0)
                    {
                        ws.Cells[r, 6].Style.Fill.PatternType = ExcelFillStyle.Solid;
                        ws.Cells[r, 6].Style.Fill.BackgroundColor.SetColor(Color.FromArgb(254, 226, 226));
                    }
                    ws.Cells[r, 7].Value = s.GyroX;
                    ws.Cells[r, 8].Value = s.GyroY;
                    ws.Cells[r, 9].Value = s.GyroZ;
                    ws.Cells[r, 10].Value = s.MagX;
                    ws.Cells[r, 11].Value = s.MagY;
                    ws.Cells[r, 12].Value = s.MagZ;
                    ws.Cells[r, 13].Value = s.MagB;
                    ws.Cells[r, 14].Value = s.Mtq1Ut;
                    ws.Cells[r, 15].Value = s.Mtq1Duty;
                    ws.Cells[r, 16].Value = s.Mtq2Ut;
                    ws.Cells[r, 17].Value = s.Mtq2Duty;
                    ws.Cells[r, 18].Value = s.RawHex ?? "";
                    r++;
                }
                ApplyBordersAndAutoFit(ws);

                var wsPkt = pkg.Workbook.Worksheets.Add("ADCS_Flash_Packets");
                WriteFlashPacketsSheet(wsPkt, packets);

                var resolvedPktLoss = pktLoss ?? ComputeIndexedLossWithAddresses("ADCS_Flash_Packets", packets.Select(p => Tuple.Create(p.PktNum, p.TotalPkts, p.FlashAddr)));
                var wsLoss = pkg.Workbook.Worksheets.Add("Packet_Loss_Summary");
                WriteLossStatsTable(wsLoss, 1, new[] {
                    resolvedPktLoss,
                    sampleLoss ?? ComputeAdcsSampleLossStats(samples)
                });
                ApplyBordersAndAutoFit(wsLoss, 85);

                var wsMiss = pkg.Workbook.Worksheets.Add("Missing_Packets_With_Address");
                WriteMissingAddressesSheet(wsMiss, resolvedPktLoss.MissingEntries);

                SavePackageSafe(pkg, path);
            }
        }

        public static void WriteEpdmExcel(
            string path,
            List<EpdmSampleRecord> samples,
            List<FlashChunkRecord> packets,
            PacketLossStats pktLoss)
        {
            using (var pkg = new ExcelPackage())
            {
                var ws = pkg.Workbook.Worksheets.Add("EPDM_Mag_Samples");
                string[] hdrs = {
                    "Frame #", "Timestamp (UTC)", "Elapsed (s)", "Flash Source",
                    "S1_X (uT)", "S1_Y (uT)", "S1_Z (uT)", "S1_|B| (uT)",
                    "S2_X (uT)", "S2_Y (uT)", "S2_Z (uT)", "S2_|B| (uT)",
                    "S3_X (uT)", "S3_Y (uT)", "S3_Z (uT)", "S3_|B| (uT)",
                    "S4_X (uT)", "S4_Y (uT)", "S4_Z (uT)", "S4_|B| (uT)",
                    "Raw Sample Hex (48B)"
                };
                for (int c = 0; c < hdrs.Length; c++) ws.Cells[1, c + 1].Value = hdrs[c];
                StyleHeaderRow(ws, hdrs.Length, Color.FromArgb(124, 58, 237));

                int r = 2;
                foreach (var s in samples)
                {
                    ws.Cells[r, 1].Value = r - 1;
                    ws.Cells[r, 2].Value = s.TimestampUtc.ToString("yyyy-MM-dd HH:mm:ss.fff");
                    ws.Cells[r, 3].Value = s.ElapsedSec;
                    ws.Cells[r, 4].Value = s.FlashSource ?? "FM-1";
                    ws.Cells[r, 5].Value = s.S1X; ws.Cells[r, 6].Value = s.S1Y; ws.Cells[r, 7].Value = s.S1Z; ws.Cells[r, 8].Value = s.S1B;
                    ws.Cells[r, 9].Value = s.S2X; ws.Cells[r, 10].Value = s.S2Y; ws.Cells[r, 11].Value = s.S2Z; ws.Cells[r, 12].Value = s.S2B;
                    ws.Cells[r, 13].Value = s.S3X; ws.Cells[r, 14].Value = s.S3Y; ws.Cells[r, 15].Value = s.S3Z; ws.Cells[r, 16].Value = s.S3B;
                    ws.Cells[r, 17].Value = s.S4X; ws.Cells[r, 18].Value = s.S4Y; ws.Cells[r, 19].Value = s.S4Z; ws.Cells[r, 20].Value = s.S4B;
                    ws.Cells[r, 21].Value = s.RawHex ?? "";
                    r++;
                }
                ApplyBordersAndAutoFit(ws);

                var wsPkt = pkg.Workbook.Worksheets.Add("EPDM_Flash_Packets");
                WriteFlashPacketsSheet(wsPkt, packets);

                var resolvedPktLoss = pktLoss ?? ComputeIndexedLossWithAddresses("EPDM_Flash_Packets", packets.Select(p => Tuple.Create(p.PktNum, p.TotalPkts, p.FlashAddr)));
                var wsLoss = pkg.Workbook.Worksheets.Add("Packet_Loss_Summary");
                WriteLossStatsTable(wsLoss, 1, new[] { resolvedPktLoss });
                ApplyBordersAndAutoFit(wsLoss, 85);

                var wsMiss = pkg.Workbook.Worksheets.Add("Missing_Packets_With_Address");
                WriteMissingAddressesSheet(wsMiss, resolvedPktLoss.MissingEntries);

                SavePackageSafe(pkg, path);
            }
        }

        private static void WriteOtherFlashExcel(string path, List<FlashChunkRecord> packets, PacketLossStats pktLoss = null)
        {
            using (var pkg = new ExcelPackage())
            {
                var seekPkts = packets.Where(p => string.Equals(p.Mission, "SEEK_PTR", StringComparison.OrdinalIgnoreCase) || HasMagicLE(p.RawBytes, 0x5345454Bu)).ToList();
                var rsvPkts  = packets.Where(p => string.Equals(p.Mission, "RSV_TABLE", StringComparison.OrdinalIgnoreCase) || HasMagicLE(p.RawBytes, 0x52535631u)).ToList();
                var flagPkts = packets.Where(p => string.Equals(p.Mission, "IMP_FLAGS", StringComparison.OrdinalIgnoreCase) || HasMagicLE(p.RawBytes, 0x53415446u)).ToList();
                var camLogPkts = packets.Where(p => string.Equals(p.Mission, "CAM_LOG", StringComparison.OrdinalIgnoreCase) || (p.FlashAddr >= 0x06400000UL && p.FlashAddr < 0x06800000UL)).ToList();

                if (flagPkts.Count > 0)
                {
                    WriteDecodedImpFlagsSheet(pkg.Workbook.Worksheets.Add("Decoded_Important_Flags"), flagPkts);
                }
                if (rsvPkts.Count > 0)
                {
                    WriteDecodedRsvTableSheet(pkg.Workbook.Worksheets.Add("Decoded_RSV_Table"), rsvPkts);
                }
                if (seekPkts.Count > 0)
                {
                    WriteDecodedSeekPtrSheet(pkg.Workbook.Worksheets.Add("Decoded_Seek_Pointer"), seekPkts);
                }
                if (camLogPkts.Count > 0)
                {
                    WriteDecodedCamLogSheet(pkg.Workbook.Worksheets.Add("Decoded_CAM_LOG"), camLogPkts);
                }

                var ws = pkg.Workbook.Worksheets.Add("Other_Flash_Packets");
                WriteFlashPacketsSheet(ws, packets);

                var resolvedLoss = pktLoss ?? ComputeIndexedLossWithAddresses("Other_Flash_Packets", packets.Select(p => Tuple.Create(p.PktNum, p.TotalPkts, p.FlashAddr)));
                var wsLoss = pkg.Workbook.Worksheets.Add("Packet_Loss_Summary");
                WriteLossStatsTable(wsLoss, 1, new[] { resolvedLoss });
                ApplyBordersAndAutoFit(wsLoss, 85);

                var wsMiss = pkg.Workbook.Worksheets.Add("Missing_Packets_With_Address");
                WriteMissingAddressesSheet(wsMiss, resolvedLoss.MissingEntries);

                SavePackageSafe(pkg, path);
            }
        }

        public static void WriteMsnLogExcel(string path, List<FlashChunkRecord> packets)
        {
            using (var pkg = new ExcelPackage())
            {
                var ws = pkg.Workbook.Worksheets.Add("Raw_Data");
                ws.Cells[1, 1].Value = "Packet Type";
                ws.Cells[1, 2].Value = "Packet Number";
                ws.Cells[1, 3].Value = "Count Packet";
                ws.Cells[1, 4].Value = "Raw Data";
                for (int i = 1; i <= 20; i++)
                {
                    ws.Cells[1, 4 + i].Value = (i == 6) ? "ADDD_6" : $"ADDR_{i}";
                }
                StyleHeaderRow(ws, 24, Color.FromArgb(30, 58, 138));

                int r = 2;
                foreach (var p in packets)
                {
                    ws.Cells[r, 1].Value = "0A";
                    ws.Cells[r, 2].Value = (p.PktNum & 0xFF).ToString("X2");
                    ws.Cells[r, 3].Value = r - 1;
                    ws.Cells[r, 4].Value = p.RawHex ?? "";
                    r++;
                }
                ApplyBordersAndAutoFit(ws, 100);
                SavePackageSafe(pkg, path);
            }
        }

        public static void SaveCameraImagePng(string path, byte[] imgBytes)
        {
            if (imgBytes == null || imgBytes.Length == 0) return;
            string tmp = path + ".tmp";
            try
            {
                using (var ms = new MemoryStream(imgBytes))
                using (var img = Image.FromStream(ms))
                {
                    img.Save(tmp, System.Drawing.Imaging.ImageFormat.Png);
                }
            }
            catch
            {
                File.WriteAllBytes(tmp, imgBytes);
            }
            if (File.Exists(path)) File.Delete(path);
            File.Move(tmp, path);
        }

        private static bool HasMagicLE(byte[] data, uint magic)
        {
            if (data == null || data.Length < 4) return false;
            return ReadUInt32LE(data, 0) == magic;
        }

        private static uint ReadUInt32LE(byte[] data, int off)
        {
            return (uint)(data[off] | (data[off + 1] << 8) | (data[off + 2] << 16) | (data[off + 3] << 24));
        }

        private static ushort ReadUInt16LE(byte[] data, int off)
        {
            return (ushort)(data[off] | (data[off + 1] << 8));
        }

        private static string DecodeRsvMissionName(byte mcuId)
        {
            switch (mcuId)
            {
                case 0x03: return "ADCS Mode 1 (Gyro+Mag)";
                case 0x04: return "CAMERA";
                case 0x05: return "EPDM (1 min)";
                case 0x06: return "ADCS Mode 2 (MTQ 5 min)";
                case 0x07: return "EPDM (3 min)";
                case 0x08: return "EPDM (5 min)";
                case 0x09: return "CAMERA VGA";
                case 0x0A: return "CAMERA QVGA";
                default:   return $"MCU_0x{mcuId:X2}";
            }
        }

        private static string DecodeSatStatusBits(uint flags)
        {
            var parts = new List<string>();
            if ((flags & (1u << 0)) != 0) parts.Add("BOOT_OK");
            if ((flags & (1u << 1)) != 0) parts.Add("WDT_PB8");
            if ((flags & (1u << 2)) != 0) parts.Add("GLOBAL_RST_24H");
            if ((flags & (1u << 3)) != 0) parts.Add("INT_FLASH_OK");
            if ((flags & (1u << 4)) != 0) parts.Add("EXT_FLASH_OK");
            if ((flags & (1u << 5)) != 0) parts.Add("ANT_DEPLOYED");
            return parts.Count > 0 ? string.Join(" | ", parts) : "NONE";
        }

        public static string TryDecodeSystemFlashSummary(ulong addr, byte[] data)
        {
            if (data == null || data.Length < 16) return null;
            uint m0 = ReadUInt32LE(data, 0);

            // 1. Seek Pointer (16B: magic="SEEK", read_index, read_offset, total_entries)
            if (m0 == 0x5345454Bu || (addr >= 0x06800000UL && addr < 0x06A00000UL))
            {
                uint rdIdx = ReadUInt32LE(data, 4);
                uint rdOff = ReadUInt32LE(data, 8);
                uint total = ReadUInt32LE(data, 12);
                uint pending = (total > rdIdx) ? (total - rdIdx) : 0u;
                return $"SEEK_PTR magic=0x{m0:X8} read_idx={rdIdx} read_off={rdOff} total={total} pending={pending}";
            }

            // 2. Important Flags (32B: magic="SATF", ver, lifetime_days, boot_cnt, global_rst_cnt, status_flags, ant_deploy_cnt, crc32)
            if (data.Length >= 32 && (m0 == 0x53415446u || (addr >= 0x07C00000UL && addr < 0x07E00000UL)))
            {
                uint ver   = ReadUInt32LE(data, 4);
                uint days  = ReadUInt32LE(data, 8);
                uint boots = ReadUInt32LE(data, 12);
                uint rsts  = ReadUInt32LE(data, 16);
                uint flgs  = ReadUInt32LE(data, 20);
                uint antC  = ReadUInt32LE(data, 24);
                uint crc   = ReadUInt32LE(data, 28);
                int antFlag = ((flgs & (1u << 5)) != 0) ? 1 : 0;
                return $"IMP_FLAGS v{ver} days={days} boots={boots} resets24h={rsts} ANT={antFlag} (tries={antC}/3) status=0x{flgs:X2} [{DecodeSatStatusBits(flgs)}] crc=0x{crc:X8}";
            }

            // 3. Reservation Table (32B per entry, up to 4 per 128B chunk)
            if (data.Length >= 32 && (m0 == 0x52535631u || (addr >= 0x07A00000UL && addr < 0x07C00000UL)))
            {
                var items = new List<string>();
                for (int off = 0; off + 32 <= data.Length; off += 32)
                {
                    if (ReadUInt32LE(data, off) != 0x52535631u) continue;
                    uint seq   = ReadUInt32LE(data, off + 4);
                    uint delay = ReadUInt32LE(data, off + 8);
                    uint tgt   = ReadUInt32LE(data, off + 12);
                    byte mcu   = data[off + 17];
                    byte st    = data[off + 29];
                    ushort bid = ReadUInt16LE(data, off + 30);
                    string stStr = (st == 1) ? "PENDING" : (st == 2 ? "DONE" : $"0x{st:X2}");
                    items.Add($"#{seq}({DecodeRsvMissionName(mcu)} +{delay}s tgt=T+{tgt}s {stStr} boot={bid})");
                }
                if (items.Count > 0) return "RSV_TABLE: " + string.Join("; ", items);
            }

            // 4. Camera Log in Hex (0x06400000..0x06800000 or 0xCA 0xD8 SOF / 0xCA 0xD9 EOF)
            bool hasCamLogSof = (data.Length >= 2 && data[0] == 0xCA && data[1] == 0xD8);
            if (hasCamLogSof || (addr >= 0x06400000UL && addr < 0x06800000UL))
            {
                var decoded = DecodeCamLogPayload(data);
                if (decoded != null && decoded.HasValidFrame)
                {
                    return decoded.FormatCompactSummary();
                }
                bool hasEof = false;
                for (int i = 0; i + 1 < data.Length; i++)
                {
                    if (data[i] == 0xCA && data[i + 1] == 0xD9) { hasEof = true; break; }
                }
                string markers = (hasCamLogSof ? "SOF(CA D8) " : "") + (hasEof ? "EOF(CA D9) " : "");
                if (string.IsNullOrEmpty(markers)) markers = "CONT ";
                return $"CAM_LOG [{markers.Trim()}] len={data.Length}B HEX: {BytesToSpacedHex(data, 0, data.Length)}";
            }

            // 5. Partition Size Table (0x07E00000..0x08000000, PSIZ header)
            if (data.Length >= 16 &&
                data[0] == (byte)'P' && data[1] == (byte)'S' && data[2] == (byte)'I' && data[3] == (byte)'Z')
            {
                byte flashId = data[5];
                byte pCount = data[6];
                uint totalFlash = (uint)(data[8] | (data[9] << 8) | (data[10] << 16) | (data[11] << 24));
                uint totalUsed  = (uint)(data[12] | (data[13] << 8) | (data[14] << 16) | (data[15] << 24));
                var parts = new List<string>();
                for (int i = 0; i < pCount; i++)
                {
                    int off = 16 + i * 24;
                    if (off + 24 > data.Length) break;
                    int nLen = 0;
                    while (nLen < 12 && data[off + nLen] != 0) nLen++;
                    string pName = Encoding.ASCII.GetString(data, off, nLen);
                    uint pBase = (uint)(data[off + 12] | (data[off + 13] << 8) | (data[off + 14] << 16) | (data[off + 15] << 24));
                    uint pTot  = (uint)(data[off + 16] | (data[off + 17] << 8) | (data[off + 18] << 16) | (data[off + 19] << 24));
                    uint pUsed = (uint)(data[off + 20] | (data[off + 21] << 8) | (data[off + 22] << 16) | (data[off + 23] << 24));
                    uint pFree = (pUsed <= pTot) ? (pTot - pUsed) : 0U;
                    double pMb = pTot / (1024.0 * 1024.0);
                    double pct = (pTot > 0U) ? (pUsed * 100.0 / pTot) : 0.0;
                    parts.Add($"{pName}@0x{pBase:X8}: {pUsed}B/{pMb:F0}MB (free {pFree}B, {pct:F1}%)");
                }
                return $"PART_SIZE FM-{flashId} ({totalUsed}B / {totalFlash / (1024U * 1024U)}MB): " + string.Join(" | ", parts);
            }
            return null;
        }

        public class DecodedCamLogInfo
        {
            public bool HasSof { get; set; }
            public bool HasEof { get; set; }
            public int BlurryCount { get; set; }
            public long BlurryBytes { get; set; }
            public int ClearCount { get; set; }
            public long ClearBytes { get; set; }
            public int CloudyCount { get; set; }
            public long CloudyBytes { get; set; }
            public int OverexposedCount { get; set; }
            public long OverexposedBytes { get; set; }
            public int UnderexposedCount { get; set; }
            public long UnderexposedBytes { get; set; }
            public int NirCount { get; set; }
            public long NirBytes { get; set; }
            public string LatestPairId { get; set; }
            public string PerImageCodes { get; set; }
            public string RawText { get; set; }
            public List<string> AllEntries { get; set; } = new List<string>();
            public bool HasAnySummary =>
                BlurryCount + ClearCount + CloudyCount + OverexposedCount + UnderexposedCount + NirCount > 0 ||
                !string.IsNullOrEmpty(LatestPairId) || !string.IsNullOrEmpty(PerImageCodes);
            public bool HasValidFrame => HasAnySummary || !string.IsNullOrWhiteSpace(RawText);

            public string FormatCompactSummary()
            {
                if (!HasAnySummary && !string.IsNullOrWhiteSpace(RawText))
                {
                    return $"CAM_LOG [TEXT: {RawText.Replace("\r", " ").Replace("\n", " | ")}]";
                }
                return $"CAM_LOG [b:{BlurryCount}/{BlurryBytes} c:{ClearCount}/{ClearBytes} d:{CloudyCount}/{CloudyBytes} " +
                       $"o:{OverexposedCount}/{OverexposedBytes} u:{UnderexposedCount}/{UnderexposedBytes} n:{NirCount}/{NirBytes} | " +
                       $"LatestID={LatestPairId ?? "?"} | Codes({PerImageCodes?.Length ?? 0})={PerImageCodes ?? ""}]";
            }

            public string FormatDetailedReport()
            {
                var sb = new StringBuilder();
                sb.AppendLine("=== CAMERA LOG DECODED ===");
                sb.AppendLine($"SOF (CA D8): {(HasSof ? "YES" : "NO")} | EOF (CA D9): {(HasEof ? "YES" : "NO")} | Frames: {Math.Max(1, AllEntries.Count)}");
                if (HasAnySummary)
                {
                    sb.AppendLine($"  [b] Blurry RGB       : {BlurryCount} images ({BlurryBytes:N0} bytes)");
                    sb.AppendLine($"  [c] Clear RGB        : {ClearCount} images ({ClearBytes:N0} bytes)");
                    sb.AppendLine($"  [d] Cloudy RGB       : {CloudyCount} images ({CloudyBytes:N0} bytes)");
                    sb.AppendLine($"  [o] Overexposed RGB  : {OverexposedCount} images ({OverexposedBytes:N0} bytes)");
                    sb.AppendLine($"  [u] Underexposed RGB : {UnderexposedCount} images ({UnderexposedBytes:N0} bytes)");
                    sb.AppendLine($"  [n] NIR              : {NirCount} images ({NirBytes:N0} bytes)");
                    if (!string.IsNullOrEmpty(LatestPairId))
                    {
                        sb.AppendLine($"Latest Captured Pair ID : {LatestPairId}");
                    }
                    if (!string.IsNullOrEmpty(PerImageCodes))
                    {
                        sb.AppendLine($"Per-Image AI Class Codes ({PerImageCodes.Length} IDs): {PerImageCodes}");
                        for (int i = 0; i < PerImageCodes.Length; i++)
                        {
                            char ch = PerImageCodes[i];
                            string desc = ch == 'b' ? "Blurry" : ch == 'c' ? "Clear" : ch == 'd' ? "Cloudy" :
                                          ch == 'o' ? "Overexposed" : ch == 'u' ? "Underexposed" : ch == 'n' ? "NIR" : ch.ToString();
                            sb.AppendLine($"  ID {i + 1:D4} : {ch} ({desc})");
                        }
                    }
                }
                if (!string.IsNullOrWhiteSpace(RawText))
                {
                    sb.AppendLine();
                    sb.AppendLine("--- Raw Log Text ---");
                    sb.AppendLine(RawText);
                }
                if (AllEntries.Count > 1)
                {
                    sb.AppendLine();
                    sb.AppendLine($"--- All Captured Log Entries ({AllEntries.Count}) ---");
                    for (int idx = 0; idx < AllEntries.Count; idx++)
                    {
                        sb.AppendLine($"[Entry #{idx + 1}] {AllEntries[idx].Replace("\r", "").Replace("\n", " | ")}");
                    }
                }
                return sb.ToString();
            }
        }

        public static void WriteDecodedCamLogText(string path, DecodedCamLogInfo info, byte[] rawBytes)
        {
            if (info == null || string.IsNullOrWhiteSpace(path)) return;
            try
            {
                var sb = new StringBuilder();
                sb.AppendLine($"Timestamp (UTC): {DateTime.UtcNow:yyyy-MM-dd HH:mm:ss}");
                sb.Append(info.FormatDetailedReport());
                if (rawBytes != null && rawBytes.Length > 0)
                {
                    sb.AppendLine();
                    sb.AppendLine($"--- Raw Hex ({rawBytes.Length} B) ---");
                    sb.AppendLine(BytesToSpacedHex(rawBytes, 0, rawBytes.Length));
                }
                File.WriteAllText(path, sb.ToString(), Encoding.UTF8);
            }
            catch { }
        }

        public static DecodedCamLogInfo DecodeCamLogPayload(byte[] data)
        {
            if (data == null || data.Length == 0) return null;
            var info = new DecodedCamLogInfo();

            // Collect all CA D8 ... CA D9 frames (supports multiple appended CAM_LOG entries)
            var frameBounds = new List<Tuple<int, int, bool, bool>>();
            int pos = 0;
            while (pos + 1 < data.Length)
            {
                int sof = -1;
                for (int i = pos; i + 1 < data.Length; i++)
                {
                    if (data[i] == 0xCA && data[i + 1] == 0xD8)
                    {
                        sof = i;
                        break;
                    }
                }
                if (sof < 0) break;

                int bodyStart = sof + 2;
                int eof = -1;
                for (int i = bodyStart; i + 1 < data.Length; i++)
                {
                    if (data[i] == 0xCA && data[i + 1] == 0xD9)
                    {
                        eof = i;
                        break;
                    }
                }
                int bodyEnd = (eof >= 0) ? eof : data.Length;
                frameBounds.Add(Tuple.Create(bodyStart, bodyEnd, true, eof >= 0));
                if (eof < 0) break;
                pos = eof + 2;
                while (pos + 1 < data.Length && data[pos] == 0xCA && data[pos + 1] == 0xD9) pos += 2;
            }

            if (frameBounds.Count == 0)
            {
                frameBounds.Add(Tuple.Create(0, data.Length, false, false));
            }

            int startIdx = frameBounds[frameBounds.Count - 1].Item1;
            int endIdx   = frameBounds[frameBounds.Count - 1].Item2;

            foreach (var fb in frameBounds)
            {
                if (fb.Item3) info.HasSof = true;
                if (fb.Item4) info.HasEof = true;
                if (fb.Item2 > fb.Item1)
                {
                    string entryTxt = Encoding.ASCII.GetString(data, fb.Item1, fb.Item2 - fb.Item1).Trim('\0', '\r', '\n', ' ');
                    if (!string.IsNullOrWhiteSpace(entryTxt))
                    {
                        info.AllEntries.Add(entryTxt);
                    }
                }
            }

            if (endIdx <= startIdx) return info;

            info.RawText = Encoding.ASCII.GetString(data, startIdx, endIdx - startIdx).Trim('\0', '\r', '\n', ' ');

            // Split at 0x0A ('\n') if present: line 1 = b:..c:..d:..o:..u:..n:.., line 2 = <latestPairId><perImageCodes>
            int nlIdx = -1;
            for (int i = startIdx; i < endIdx; i++)
            {
                if (data[i] == 0x0A) { nlIdx = i; break; }
            }

            string summaryAscii = Encoding.ASCII.GetString(data, startIdx, (nlIdx >= 0 ? nlIdx : endIdx) - startIdx);
            Action<string, Action<int, long>> parseCat = (key, setter) =>
            {
                var m = Regex.Match(summaryAscii, key + @":(\d+)/(\d+)");
                if (m.Success &&
                    int.TryParse(m.Groups[1].Value, out int cnt) &&
                    long.TryParse(m.Groups[2].Value, out long sz))
                {
                    setter(cnt, sz);
                }
            };
            parseCat("b", (c, s) => { info.BlurryCount = c; info.BlurryBytes = s; });
            parseCat("c", (c, s) => { info.ClearCount = c; info.ClearBytes = s; });
            parseCat("d", (c, s) => { info.CloudyCount = c; info.CloudyBytes = s; });
            parseCat("o", (c, s) => { info.OverexposedCount = c; info.OverexposedBytes = s; });
            parseCat("u", (c, s) => { info.UnderexposedCount = c; info.UnderexposedBytes = s; });
            parseCat("n", (c, s) => { info.NirCount = c; info.NirBytes = s; });

            if (nlIdx >= 0 && nlIdx + 1 < endIdx)
            {
                string tail = Encoding.ASCII.GetString(data, nlIdx + 1, endIdx - (nlIdx + 1)).Trim('\0', '\r', '\n', ' ');
                var mTail = Regex.Match(tail, @"^(\d{1,4})([A-Za-z]+)$");
                if (mTail.Success)
                {
                    if (int.TryParse(mTail.Groups[1].Value, out int pid))
                        info.LatestPairId = pid.ToString("D4");
                    else
                        info.LatestPairId = mTail.Groups[1].Value;
                    info.PerImageCodes = mTail.Groups[2].Value;
                }
                else
                {
                    // Handle 2-byte binary latest ID followed by ASCII codes if binary
                    int lenAfterNl = endIdx - (nlIdx + 1);
                    if (lenAfterNl >= 2 && data[nlIdx + 1] < 0x30)
                    {
                        int binId = (data[nlIdx + 1] << 8) | data[nlIdx + 2];
                        info.LatestPairId = binId.ToString("D4");
                        if (lenAfterNl > 2)
                        {
                            info.PerImageCodes = Encoding.ASCII.GetString(data, nlIdx + 3, lenAfterNl - 2).Trim('\0', '\r', '\n', ' ');
                        }
                    }
                    else
                    {
                        info.LatestPairId = tail;
                    }
                }
            }

            return info;
        }

        private static void WriteDecodedCamLogSheet(ExcelWorksheet ws, List<FlashChunkRecord> packets)
        {
            string[] hdrs = {
                "SN", "Timestamp (UTC)", "Flash Source", "Packet #", "Flash Addr (Hex)",
                "Markers", "Len (B)", "Blurry (b)", "Clear (c)", "Cloudy (d)", "Overexp (o)", "Underexp (u)", "NIR (n)",
                "Latest Pair ID", "AI Class Codes", "CAM_LOG Hex", "ASCII Preview"
            };
            for (int c = 0; c < hdrs.Length; c++) ws.Cells[1, c + 1].Value = hdrs[c];
            StyleHeaderRow(ws, hdrs.Length, Color.FromArgb(88, 28, 135));

            int r = 2;
            foreach (var p in packets)
            {
                if (p.RawBytes == null || p.RawBytes.Length == 0) continue;
                var dec = DecodeCamLogPayload(p.RawBytes);
                bool hasSof = dec != null && dec.HasSof;
                bool hasEof = dec != null && dec.HasEof;
                string markers = ((hasSof ? "SOF(CA D8) " : "") + (hasEof ? "EOF(CA D9)" : "")).Trim();
                if (string.IsNullOrEmpty(markers)) markers = "CONT";
                ws.Cells[r, 1].Value = r - 1;
                ws.Cells[r, 2].Value = p.TimestampUtc.ToString("yyyy-MM-dd HH:mm:ss.fff");
                ws.Cells[r, 3].Value = p.FlashSource ?? "FM-1";
                ws.Cells[r, 4].Value = p.PktNum;
                ws.Cells[r, 5].Value = $"0x{p.FlashAddr:X8}";
                ws.Cells[r, 6].Value = markers;
                ws.Cells[r, 7].Value = p.RawBytes.Length;
                ws.Cells[r, 8].Value = dec != null ? $"{dec.BlurryCount}/{dec.BlurryBytes}" : "";
                ws.Cells[r, 9].Value = dec != null ? $"{dec.ClearCount}/{dec.ClearBytes}" : "";
                ws.Cells[r, 10].Value = dec != null ? $"{dec.CloudyCount}/{dec.CloudyBytes}" : "";
                ws.Cells[r, 11].Value = dec != null ? $"{dec.OverexposedCount}/{dec.OverexposedBytes}" : "";
                ws.Cells[r, 12].Value = dec != null ? $"{dec.UnderexposedCount}/{dec.UnderexposedBytes}" : "";
                ws.Cells[r, 13].Value = dec != null ? $"{dec.NirCount}/{dec.NirBytes}" : "";
                ws.Cells[r, 14].Value = dec?.LatestPairId ?? "";
                ws.Cells[r, 15].Value = dec?.PerImageCodes ?? "";
                ws.Cells[r, 16].Value = BytesToSpacedHex(p.RawBytes, 0, p.RawBytes.Length);
                ws.Cells[r, 17].Value = BytesToPrintableAscii(p.RawBytes, 0, p.RawBytes.Length);
                r++;
            }
            ApplyBordersAndAutoFit(ws, 90);
        }

        public static void WriteDecodedCamLogExcel(string path, DecodedCamLogInfo info, byte[] rawBytes)
        {
            if (info == null) return;
            using (var pkg = new ExcelPackage())
            {
                var ws = pkg.Workbook.Worksheets.Add("Decoded_CAM_LOG");
                string[] hdrs = { "Field", "Code", "Count", "Total Bytes", "Details" };
                for (int c = 0; c < hdrs.Length; c++) ws.Cells[1, c + 1].Value = hdrs[c];
                StyleHeaderRow(ws, hdrs.Length, Color.FromArgb(88, 28, 135));

                var rows = new[]
                {
                    Tuple.Create("SOF Header", "CA D8", info.HasSof ? "1" : "0", "", info.HasSof ? "Start-of-frame header found" : "Not found"),
                    Tuple.Create("Blurry RGB", "b", info.BlurryCount.ToString(), info.BlurryBytes.ToString(), $"{info.BlurryCount} blurry RGB images ({info.BlurryBytes:N0} bytes total)"),
                    Tuple.Create("Clear RGB", "c", info.ClearCount.ToString(), info.ClearBytes.ToString(), $"{info.ClearCount} clear RGB images ({info.ClearBytes:N0} bytes total)"),
                    Tuple.Create("Cloudy RGB", "d", info.CloudyCount.ToString(), info.CloudyBytes.ToString(), $"{info.CloudyCount} cloudy RGB images ({info.CloudyBytes:N0} bytes total)"),
                    Tuple.Create("Overexposed RGB", "o", info.OverexposedCount.ToString(), info.OverexposedBytes.ToString(), $"{info.OverexposedCount} overexposed RGB images ({info.OverexposedBytes:N0} bytes total)"),
                    Tuple.Create("Underexposed RGB", "u", info.UnderexposedCount.ToString(), info.UnderexposedBytes.ToString(), $"{info.UnderexposedCount} underexposed RGB images ({info.UnderexposedBytes:N0} bytes total)"),
                    Tuple.Create("NIR Images", "n", info.NirCount.ToString(), info.NirBytes.ToString(), $"{info.NirCount} NIR images ({info.NirBytes:N0} bytes total)"),
                    Tuple.Create("Latest Captured Pair ID", "ID", info.LatestPairId ?? "", "", $"Latest captured pair ID ({info.LatestPairId ?? ""})"),
                    Tuple.Create("Per-Image AI Class Codes", "Codes", (info.PerImageCodes?.Length ?? 0).ToString(), "", info.PerImageCodes ?? ""),
                    Tuple.Create("EOF Footer", "CA D9", info.HasEof ? "1" : "0", "", info.HasEof ? "End-of-frame footer found" : "Not found")
                };

                int r = 2;
                foreach (var row in rows)
                {
                    ws.Cells[r, 1].Value = row.Item1;
                    ws.Cells[r, 2].Value = row.Item2;
                    ws.Cells[r, 3].Value = row.Item3;
                    ws.Cells[r, 4].Value = row.Item4;
                    ws.Cells[r, 5].Value = row.Item5;
                    r++;
                }
                ApplyBordersAndAutoFit(ws, 90);

                if (!string.IsNullOrEmpty(info.PerImageCodes))
                {
                    var wsIds = pkg.Workbook.Worksheets.Add("Per_Image_IDs");
                    wsIds.Cells[1, 1].Value = "Pair ID";
                    wsIds.Cells[1, 2].Value = "AI Class Code";
                    wsIds.Cells[1, 3].Value = "Classification";
                    StyleHeaderRow(wsIds, 3, Color.FromArgb(30, 58, 138));
                    for (int i = 0; i < info.PerImageCodes.Length; i++)
                    {
                        char ch = info.PerImageCodes[i];
                        string desc = ch == 'b' ? "Blurry" : ch == 'c' ? "Clear" : ch == 'd' ? "Cloudy" :
                                      ch == 'o' ? "Overexposed" : ch == 'u' ? "Underexposed" : ch == 'n' ? "NIR" : ch.ToString();
                        wsIds.Cells[i + 2, 1].Value = (i + 1).ToString("D4");
                        wsIds.Cells[i + 2, 2].Value = ch.ToString();
                        wsIds.Cells[i + 2, 3].Value = desc;
                    }
                    ApplyBordersAndAutoFit(wsIds, 60);
                }

                if (rawBytes != null && rawBytes.Length > 0)
                {
                    var wsRaw = pkg.Workbook.Worksheets.Add("Raw_Data");
                    wsRaw.Cells[1, 1].Value = "Packet Type";
                    wsRaw.Cells[1, 2].Value = "Len (B)";
                    wsRaw.Cells[1, 3].Value = "Raw Hex";
                    StyleHeaderRow(wsRaw, 3, Color.FromArgb(51, 65, 85));
                    wsRaw.Cells[2, 1].Value = "CAM_LOG";
                    wsRaw.Cells[2, 2].Value = rawBytes.Length;
                    wsRaw.Cells[2, 3].Value = BytesToSpacedHex(rawBytes, 0, rawBytes.Length);
                    ApplyBordersAndAutoFit(wsRaw, 100);
                }

                SavePackageSafe(pkg, path);
            }
        }

        private static void WriteDecodedSeekPtrSheet(ExcelWorksheet ws, List<FlashChunkRecord> packets)
        {
            string[] hdrs = {
                "SN", "Timestamp (UTC)", "Flash Source", "Packet #", "Flash Addr (Hex)",
                "Magic", "Read Index", "Read Offset (B)", "Total Entries", "Pending Count", "Raw Hex (16B)"
            };
            for (int c = 0; c < hdrs.Length; c++) ws.Cells[1, c + 1].Value = hdrs[c];
            StyleHeaderRow(ws, hdrs.Length, Color.FromArgb(30, 64, 175));

            int r = 2;
            foreach (var p in packets)
            {
                if (p.RawBytes == null || p.RawBytes.Length < 16) continue;
                uint m0    = ReadUInt32LE(p.RawBytes, 0);
                uint rdIdx = ReadUInt32LE(p.RawBytes, 4);
                uint rdOff = ReadUInt32LE(p.RawBytes, 8);
                uint total = ReadUInt32LE(p.RawBytes, 12);
                ws.Cells[r, 1].Value = r - 1;
                ws.Cells[r, 2].Value = p.TimestampUtc.ToString("yyyy-MM-dd HH:mm:ss.fff");
                ws.Cells[r, 3].Value = p.FlashSource ?? "FM-1";
                ws.Cells[r, 4].Value = p.PktNum;
                ws.Cells[r, 5].Value = $"0x{p.FlashAddr:X8}";
                ws.Cells[r, 6].Value = (m0 == 0x5345454Bu) ? "SEEK (OK)" : $"0x{m0:X8}";
                ws.Cells[r, 7].Value = rdIdx;
                ws.Cells[r, 8].Value = rdOff;
                ws.Cells[r, 9].Value = total;
                ws.Cells[r, 10].Value = (total > rdIdx) ? (total - rdIdx) : 0u;
                ws.Cells[r, 11].Value = BytesToSpacedHex(p.RawBytes, 0, 16);
                r++;
            }
            ApplyBordersAndAutoFit(ws, 60);
        }

        private static void WriteDecodedRsvTableSheet(ExcelWorksheet ws, List<FlashChunkRecord> packets)
        {
            string[] hdrs = {
                "SN", "Timestamp (UTC)", "Flash Source", "Packet #", "Seq ID (Priority)",
                "Mission", "Delay (s)", "Target Uptime (s)", "State", "Boot ID", "Command (13B Hex)"
            };
            for (int c = 0; c < hdrs.Length; c++) ws.Cells[1, c + 1].Value = hdrs[c];
            StyleHeaderRow(ws, hdrs.Length, Color.FromArgb(124, 45, 18));

            int r = 2;
            foreach (var p in packets)
            {
                if (p.RawBytes == null || p.RawBytes.Length < 32) continue;
                for (int off = 0; off + 32 <= p.RawBytes.Length; off += 32)
                {
                    if (ReadUInt32LE(p.RawBytes, off) != 0x52535631u) continue;
                    uint seq   = ReadUInt32LE(p.RawBytes, off + 4);
                    uint delay = ReadUInt32LE(p.RawBytes, off + 8);
                    uint tgt   = ReadUInt32LE(p.RawBytes, off + 12);
                    byte mcu   = p.RawBytes[off + 17];
                    byte st    = p.RawBytes[off + 29];
                    ushort bid = ReadUInt16LE(p.RawBytes, off + 30);
                    ws.Cells[r, 1].Value = r - 1;
                    ws.Cells[r, 2].Value = p.TimestampUtc.ToString("yyyy-MM-dd HH:mm:ss.fff");
                    ws.Cells[r, 3].Value = p.FlashSource ?? "FM-1";
                    ws.Cells[r, 4].Value = p.PktNum;
                    ws.Cells[r, 5].Value = seq;
                    ws.Cells[r, 6].Value = DecodeRsvMissionName(mcu);
                    ws.Cells[r, 7].Value = delay;
                    ws.Cells[r, 8].Value = tgt;
                    ws.Cells[r, 9].Value = (st == 1) ? "PENDING" : (st == 2 ? "DONE" : $"0x{st:X2}");
                    ws.Cells[r, 10].Value = bid;
                    ws.Cells[r, 11].Value = BytesToSpacedHex(p.RawBytes, off + 16, 13);
                    r++;
                }
            }
            ApplyBordersAndAutoFit(ws, 60);
        }

        private static void WriteDecodedImpFlagsSheet(ExcelWorksheet ws, List<FlashChunkRecord> packets)
        {
            string[] hdrs = {
                "SN", "Timestamp (UTC)", "Flash Source", "Packet #", "Magic", "Version",
                "Lifetime Days", "Boot Count", "24h Global Resets", "ANT Deployed",
                "ANT Deploy Tries", "Status Flags (Hex)", "Decoded Status Bits", "CRC-32 (Hex)"
            };
            for (int c = 0; c < hdrs.Length; c++) ws.Cells[1, c + 1].Value = hdrs[c];
            StyleHeaderRow(ws, hdrs.Length, Color.FromArgb(6, 95, 70));

            int r = 2;
            foreach (var p in packets)
            {
                if (p.RawBytes == null || p.RawBytes.Length < 32) continue;
                uint m0    = ReadUInt32LE(p.RawBytes, 0);
                uint ver   = ReadUInt32LE(p.RawBytes, 4);
                uint days  = ReadUInt32LE(p.RawBytes, 8);
                uint boots = ReadUInt32LE(p.RawBytes, 12);
                uint rsts  = ReadUInt32LE(p.RawBytes, 16);
                uint flgs  = ReadUInt32LE(p.RawBytes, 20);
                uint antC  = ReadUInt32LE(p.RawBytes, 24);
                uint crc   = ReadUInt32LE(p.RawBytes, 28);
                ws.Cells[r, 1].Value = r - 1;
                ws.Cells[r, 2].Value = p.TimestampUtc.ToString("yyyy-MM-dd HH:mm:ss.fff");
                ws.Cells[r, 3].Value = p.FlashSource ?? "FM-1";
                ws.Cells[r, 4].Value = p.PktNum;
                ws.Cells[r, 5].Value = (m0 == 0x53415446u) ? "SATF (OK)" : $"0x{m0:X8}";
                ws.Cells[r, 6].Value = ver;
                ws.Cells[r, 7].Value = days;
                ws.Cells[r, 8].Value = boots;
                ws.Cells[r, 9].Value = rsts;
                ws.Cells[r, 10].Value = ((flgs & (1u << 5)) != 0) ? 1 : 0;
                ws.Cells[r, 11].Value = antC;
                ws.Cells[r, 12].Value = $"0x{flgs:X8}";
                ws.Cells[r, 13].Value = DecodeSatStatusBits(flgs);
                ws.Cells[r, 14].Value = $"0x{crc:X8}";
                r++;
            }
            ApplyBordersAndAutoFit(ws, 65);
        }

        private static void WriteFlashPacketsSheet(ExcelWorksheet ws, List<FlashChunkRecord> packets)
        {
            string[] hdrs = {
                "SN", "Timestamp (UTC)", "Elapsed (s)", "Flash Source", "Call Sign", "Mission",
                "Packet #", "Total Expected", "Lost Before", "Packet Loss Status",
                "Flash Addr (Hex)", "Data Len (B)", "Status Byte", "RSSI (dBm)",
                "Raw Packet Data (Hex)", "Full AX.25 Packet (7E..7E)"
            };
            for (int c = 0; c < hdrs.Length; c++) ws.Cells[1, c + 1].Value = hdrs[c];
            StyleHeaderRow(ws, hdrs.Length, Color.FromArgb(51, 65, 85));

            int r = 2;
            foreach (var p in packets)
            {
                ws.Cells[r, 1].Value = r - 1;
                ws.Cells[r, 2].Value = p.TimestampUtc.ToString("yyyy-MM-dd HH:mm:ss.fff");
                ws.Cells[r, 3].Value = p.ElapsedSec;
                ws.Cells[r, 4].Value = p.FlashSource ?? "FM-1";
                ws.Cells[r, 5].Value = p.CallSign ?? "";
                ws.Cells[r, 6].Value = p.Mission ?? "";
                ws.Cells[r, 7].Value = p.PktNum;
                ws.Cells[r, 8].Value = p.TotalPkts;
                ws.Cells[r, 9].Value = p.LostBefore;
                ws.Cells[r, 10].Value = p.LossStatus ?? "OK";
                if (p.LostBefore > 0)
                {
                    ws.Cells[r, 9, r, 10].Style.Fill.PatternType = ExcelFillStyle.Solid;
                    ws.Cells[r, 9, r, 10].Style.Fill.BackgroundColor.SetColor(Color.FromArgb(254, 226, 226));
                }
                ws.Cells[r, 11].Value = $"0x{p.FlashAddr:X8}";
                ws.Cells[r, 12].Value = p.DataLen;
                ws.Cells[r, 13].Value = p.Status;
                if (p.RssiDbm.HasValue) ws.Cells[r, 14].Value = p.RssiDbm.Value;
                ws.Cells[r, 15].Value = p.RawHex ?? "";
                ws.Cells[r, 16].Value = p.FullAx25Hex ?? "";
                r++;
            }
            ApplyBordersAndAutoFit(ws, 85);
        }

        private static byte[] ReassembleCameraBytes(List<CameraChunkRecord> chunks)
        {
            if (chunks == null || chunks.Count == 0) return null;
            var dict = new Dictionary<int, byte[]>();
            foreach (var c in chunks)
            {
                if (c.RawBytes == null || c.RawBytes.Length == 0 || IsAllZeroOrAllFf(c.RawBytes)) continue;
                int idx = (c.Offset > 0 && c.Offset % 128 == 0) ? (int)(c.Offset / 128) : (c.PktNum > 0 ? c.PktNum - 1 : 0);
                dict[idx] = c.RawBytes;
            }
            if (dict.Count == 0) return null;

            int minIdx = dict.Keys.Min();
            int maxIdx = dict.Keys.Max();
            using (var ms = new MemoryStream())
            {
                for (int i = minIdx; i <= maxIdx; i++)
                {
                    if (dict.TryGetValue(i, out byte[] cd)) ms.Write(cd, 0, cd.Length);
                    else ms.Write(new byte[128], 0, 128);
                }
                byte[] assembled = ms.ToArray();
                int soi = -1, eoi = -1;
                for (int k = 0; k < assembled.Length - 1; k++)
                {
                    if (assembled[k] == 0xFF && assembled[k + 1] == 0xD8 && soi == -1) soi = k;
                    if (assembled[k] == 0xFF && assembled[k + 1] == 0xD9) eoi = k + 2;
                }
                if (soi != -1 && eoi != -1 && eoi > soi)
                {
                    byte[] trimmed = new byte[eoi - soi];
                    Array.Copy(assembled, soi, trimmed, 0, eoi - soi);
                    return trimmed;
                }
                return assembled;
            }
        }

        // ====================================================================
        // UTILITY HELPERS
        // ====================================================================

        private static bool IsChunkMagic(byte b0, byte b1, out bool isCam)
        {
            if ((b0 == 0xFE && b1 == 0xCA) || (b0 == 0xCA && b1 == 0xFE))
            {
                isCam = true;
                return true;
            }
            isCam = false;
            return (b0 == 0xDA && b1 == 0xDB) || (b0 == 0xDB && b1 == 0xDA) ||
                   (b0 == 0xF0 && b1 == 0xFD) || (b0 == 0xFD && b1 == 0xF0);
        }

        private static string DetermineFlashMission(ulong addr, byte[] data, string missionHint = "")
        {
            if (addr >= 0x06800000UL && addr < 0x06A00000UL) return "SEEK_PTR";
            if (addr >= 0x06A00000UL && addr < 0x07200000UL) return "EPDM";
            if (addr >= 0x07200000UL && addr < 0x07A00000UL) return "DP_M";
            if (addr >= 0x07A00000UL && addr < 0x07C00000UL) return "RSV_TABLE";
            if (addr >= 0x07C00000UL && addr < 0x07E00000UL) return "IMP_FLAGS";
            if (addr >= 0x04200000UL && addr < 0x04800000UL) return "ADCS";
            if (addr >= 0x04000000UL && addr < 0x04200000UL) return "ADCS";
            if (addr >= 0x04800000UL && addr < 0x05600000UL) return "CAM_RGB";
            if (addr >= 0x05600000UL && addr < 0x06400000UL) return "CAM_NIR";
            if (addr >= 0x06400000UL && addr < 0x06800000UL) return "CAM_LOG";
            if (addr >= 0x02000000UL && addr < 0x04000000UL) return "HK_2";
            if (addr < 0x02000000UL && !string.IsNullOrEmpty(missionHint) && missionHint != "HK_1")
            {
                return missionHint;
            }
            if (addr > 0 && addr < 0x02000000UL) return "HK_1";

            // Magic-byte fallback when flash address is 0
            if (data != null && data.Length >= 4)
            {
                uint m0 = ReadUInt32LE(data, 0);
                if (m0 == 0x5345454Bu) return "SEEK_PTR";
                if (m0 == 0x52535631u) return "RSV_TABLE";
                if (m0 == 0x53415446u) return "IMP_FLAGS";
                string hex = BitConverter.ToString(data).Replace("-", "");
                if (hex.Contains("4550444D")) return "EPDM";
                if (hex.Contains("41444353")) return "ADCS";
            }
            if (addr == 0 && data != null && data.Length >= 128 &&
                ((data[32] == 0x55 && data[33] == 0xAA) || (data[32] == 0xAA && data[33] == 0x55)))
            {
                return "HK_1";
            }
            if (addr == 0 && data != null && data.Length >= 128 &&
                ((data[70] == 0x66 && data[71] == 0xBB) || (data[70] == 0xBB && data[71] == 0x66)))
            {
                return "HK_2";
            }
            return "FLASH";
        }

        private static short ReadInt16BE(string hex, int offset)
        {
            return unchecked((short)Convert.ToUInt16(hex.Substring(offset, 4), 16));
        }

        private static int ReadInt32BE(string hex, int offset)
        {
            return unchecked((int)Convert.ToUInt32(hex.Substring(offset, 8), 16));
        }

        private static bool TryParseDoubleInv(string s, out double val)
        {
            return double.TryParse(s, NumberStyles.Float, CultureInfo.InvariantCulture, out val);
        }

        public static string BytesToSpacedHex(byte[] buf, int offset, int length)
        {
            if (buf == null || length <= 0) return "";
            var sb = new StringBuilder(length * 3);
            for (int i = 0; i < length; i++)
            {
                if (i > 0) sb.Append(' ');
                sb.AppendFormat("{0:X2}", buf[offset + i]);
            }
            return sb.ToString();
        }

        public static string FormatSpacedHex(string compactHex)
        {
            if (string.IsNullOrEmpty(compactHex)) return "";
            var sb = new StringBuilder(compactHex.Length + compactHex.Length / 2);
            for (int i = 0; i < compactHex.Length; i += 2)
            {
                if (i > 0) sb.Append(' ');
                sb.Append(compactHex.Substring(i, Math.Min(2, compactHex.Length - i)));
            }
            return sb.ToString();
        }

        private static byte[] HexToBytes(string hex)
        {
            hex = Regex.Replace(hex ?? "", @"[^0-9a-fA-F]", "");
            int n = hex.Length / 2;
            byte[] b = new byte[n];
            for (int i = 0; i < n; i++) b[i] = Convert.ToByte(hex.Substring(i * 2, 2), 16);
            return b;
        }

        private static bool IsAllZeroOrAllFf(byte[] buf)
        {
            if (buf == null || buf.Length == 0) return true;
            bool z = true, f = true;
            for (int i = 0; i < buf.Length; i++)
            {
                if (buf[i] != 0x00) z = false;
                if (buf[i] != 0xFF) f = false;
                if (!z && !f) return false;
            }
            return true;
        }

        private static string BytesToPrintableAscii(byte[] buf, int offset, int len)
        {
            var sb = new StringBuilder(len);
            for (int i = 0; i < len; i++)
            {
                byte b = buf[offset + i];
                sb.Append(b >= 32 && b <= 126 ? (char)b : '.');
            }
            return sb.ToString();
        }

        private static bool IsMostlyPrintable(byte[] buf)
        {
            if (buf == null || buf.Length == 0) return false;
            int printable = 0;
            for (int i = 0; i < buf.Length; i++)
            {
                if ((buf[i] >= 32 && buf[i] <= 126) || buf[i] == 9 || buf[i] == 10 || buf[i] == 13)
                    printable++;
            }
            return printable * 10 >= buf.Length * 8;
        }
    }
}
