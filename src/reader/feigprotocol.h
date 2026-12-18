#pragma once

#include <QByteArray>
#include <QString>
#include <optional>

// FEIG ISO host protocol framing, as FEIG HF readers (ID ISC.MR102, ID MR103
// and their relatives) speak it over USB, serial and TCP.
//
//   standard request:  LEN  COM-ADR  CMD  DATA…  CRC16-LSB  CRC16-MSB
//   advanced request:  02  LEN-MSB  LEN-LSB  COM-ADR  CMD  DATA…  CRC16
//   responses add a STATUS byte after CMD
//
// LEN counts the whole frame. The CRC is CRC-16 with polynomial 0x8408
// (reflected 0x1021), preset 0xFFFF, over every byte before it.
namespace feig {

quint16 crc16(const QByteArray &data);

// `advanced` forces the advanced frame (02, two length bytes) even for short requests.
QByteArray buildRequest(quint8 address, quint8 command, const QByteArray &data, bool advanced = false);
QByteArray buildResponse(quint8 address, quint8 command, quint8 status, const QByteArray &data);

struct Frame {
    quint8 address = 0;
    quint8 command = 0;
    quint8 status = 0; // responses only
    QByteArray data;
};

// The length the frame at the start of `bytes` claims, or 0 if it can't tell.
int frameLength(const QByteArray &bytes);
std::optional<Frame> parseResponse(const QByteArray &bytes, QString *error = nullptr);
std::optional<Frame> parseRequest(const QByteArray &bytes, QString *error = nullptr);

// Commands and status codes used by Tag Magic.
enum Command : quint8 {
    ReadConfiguration = 0x80,
    SoftwareVersion = 0x65,
    RfReset = 0x69,
    IsoCommand = 0xB0,
};
enum IsoCommandCode : quint8 {
    Inventory = 0x01,
    ReadMultipleBlocks = 0x23,
    WriteMultipleBlocks = 0x24,
    WriteAfi = 0x27,
    WriteDsfid = 0x29,
    GetSystemInformation = 0x2B,
};
enum Status : quint8 {
    Ok = 0x00,
    NoTransponder = 0x01,
    DataFalse = 0x02,
    WriteError = 0x03,
    AddressError = 0x04,
    WrongTransponderType = 0x05,
    RfCommunicationError = 0x83,
    RfWarning = 0x84,
    MoreData = 0x94,
    IsoError = 0x95,
};
enum AddressMode : quint8 { NonAddressed = 0x00, Addressed = 0x01 };
// MODE bit of Read Multiple Blocks: report each block's security (lock)
// status. Without it the reader sends 00 for every block.
constexpr quint8 WithSecurityStatus = 0x08;
// CFG4, the transponder parameters: byte 6 bits 3-2 are WR-OPTION, the ISO
// 15693 option flag the reader uses for writes.
constexpr quint8 TransponderConfig = 0x04;
enum WriteOption : quint8 { WriteOptionAutomatic = 0, WriteOptionZero = 2, WriteOptionOne = 3 };

QString statusText(quint8 status);
QString isoErrorText(quint8 code);

} // namespace feig
