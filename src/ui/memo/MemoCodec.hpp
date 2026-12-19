#pragma once
#include "MemoTypes.hpp"
namespace memo {struct DecodeResult {Outcome status;Snapshot value;};DecodeResult decode(QByteArray);QByteArray encode(const Snapshot&);}
