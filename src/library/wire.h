#pragma once
#include <QByteArray>
#include <QCborMap>
#include <QtEndian>

// Messages between the jukebox and its librarian: a four-byte length, then CBOR.
inline QByteArray packMessage(const QCborMap &m)
{
    const QByteArray body = m.toCborValue().toCbor();
    QByteArray out(4, Qt::Uninitialized);
    qToLittleEndian<quint32>(quint32(body.size()), out.data());
    return out + body;
}
