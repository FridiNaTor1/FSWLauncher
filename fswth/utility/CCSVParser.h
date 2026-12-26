#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CCSVParser {
public:
    CCSVParser();
    ~CCSVParser();
    bool InitFromFile(const char *pszFilename);
    void InitFromBuffer(char *pszBuffer);
    int GetNumColumns() const;
    int GetNumRows() const;
    const char *GetAt(int row, int column) const;
    bool GetFloatAt(int row, int column, float &dest) const;
    bool IsEmptyRow(int row) const;
    void CountColumnsAndRows();
    void ParseAndFillCells();

    char *_pszBuffer;
    int _columns;
    int _rows;
    char **_ppszCells;
};

}  // namespace fswth
