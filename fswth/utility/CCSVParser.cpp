#include "fswth/utility/CCSVParser.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

#include "fswth/runtime/files.h"
#include "fswth/runtime/strings.h"

namespace fswth {

CCSVParser::CCSVParser() {
    _pszBuffer = nullptr;
    _ppszCells = nullptr;
}

CCSVParser::~CCSVParser() {
    delete[] _pszBuffer;
    delete[] _ppszCells;
}

bool CCSVParser::InitFromFile(const char *pszFilename) {
    std::vector<unsigned char> data;
    if (!files::Read(pszFilename, data))
        return false;
    auto *buffer = new char[data.size() + 1];
    std::copy(data.begin(), data.end(), buffer);
    buffer[data.size()] = 0;
    InitFromBuffer(buffer);
    return true;
}

void CCSVParser::InitFromBuffer(char *pszBuffer) {
    _pszBuffer = pszBuffer;
    CountColumnsAndRows();
    _ppszCells = new char *[_columns * _rows];
    std::fill_n(_ppszCells, _columns * _rows, _pszBuffer + str::Len(_pszBuffer));
    ParseAndFillCells();
}

const char *CCSVParser::GetAt(int row, int column) const {
    if (row < 0 || row >= _rows || column < 0 || column >= _columns || !_ppszCells || !_pszBuffer)
        return "";
    return _ppszCells[_columns * row + column];
}

bool CCSVParser::GetFloatAt(int row, int column, float &dest) const {
    const char *text = GetAt(row, column);
    if (!*text)
        return false;
    dest = static_cast<float>(std::atof(text));
    return true;
}

bool CCSVParser::IsEmptyRow(int row) const {
    for (int column = 0; column < _columns; column++)
        if (*GetAt(row, column))
            return false;
    return true;
}

void CCSVParser::CountColumnsAndRows() {
    _columns = 0;
    _rows = 0;
    for (const char *p = _pszBuffer;; p++) {
        _rows++;
        int columns = 1;
        for (; *p && *p != '\n' && *p != '\r'; p++)
            if (*p == ',')
                columns++;
        if ((*p == '\n' && p[1] == '\r') || (*p == '\r' && p[1] == '\n'))
            p++;
        _columns = std::max(_columns, columns);
        if (!*p)
            return;
    }
}

void CCSVParser::ParseAndFillCells() {
    char *p = _pszBuffer;
    for (int row = 0;; row++) {
        _ppszCells[_columns * row] = p;
        int column = 0;
        for (; *p && *p != '\n' && *p != '\r'; p++) {
            if (*p == ',') {
                *p = 0;
                _ppszCells[_columns * row + ++column] = p + 1;
            }
        }
        const char end = *p;
        if (!end)
            return;
        *p++ = 0;
        if ((end == '\n' && *p == '\r') || (end == '\r' && *p == '\n'))
            *p++ = 0;
    }
}

int CCSVParser::GetNumColumns() const {
    return _columns;  // inlined
}

int CCSVParser::GetNumRows() const {
    return _rows;  // inlined
}

}  // namespace fswth
