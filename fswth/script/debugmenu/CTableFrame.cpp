#include "fswth/script/debugmenu/CTableFrame.h"

#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector2.h"

namespace fswth {

static const float DEFAULT_CELL_WIDTH = 10.0f;
static const float DEFAULT_CELL_HEIGHT = 10.0f;

CTableFrame::CTableCell::CTableCell() : _pFrame(nullptr), _eAlignment(CENTER) {}

CTableFrame::CTableCell::~CTableCell() {
    delete _pFrame;
}

CTableFrame::CTableFrame()
    : _iColumnCount(0), _iRowCount(0), _pTableArray(nullptr), _pColumnMinWidths(nullptr), _pRowMinHeights(nullptr),
      _pColumnActualWidths(nullptr), _pRowActualHeights(nullptr) {}

CTableFrame::~CTableFrame() {
    DeallocateTableData();
}

void CTableFrame::Render(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) {
    CFrame::Render(pCamera, mParentMatrix);
    if (!_iRowCount || !_iColumnCount)
        return;
    const ZeroVector2 vCenter = GetCenter();
    const float fLeft = vCenter.x - (GetWidth() - _vSize.x) * 0.5f;
    float fY = vCenter.y - (GetHeight() - _vSize.y) * 0.5f;
    for (int iRow = 0; iRow < _iRowCount; iRow++) {
        fY += _pRowActualHeights[iRow] * 0.5f;
        float fX = fLeft;
        for (int iColumn = 0; iColumn < _iColumnCount; iColumn++) {
            fX += _pColumnActualWidths[iColumn] * 0.5f;
            ZeroMatrix mCell = mParentMatrix;
            mCell.posit___.x += fX;
            mCell.posit___.y += fY;
            if (CFrame *pFrame = GetTableCell(iColumn, iRow)->_pFrame)
                pFrame->Render(pCamera, mCell);
            fX += _pColumnActualWidths[iColumn] * 0.5f;
        }
        fY += _pRowActualHeights[iRow] * 0.5f;
    }
}

void CTableFrame::Update(float fElapsedTime) {
    // only the first row, as in the original
    for (int i = 0; i < _iColumnCount; i++) {
        CTableCell *pCell = GetTableCell(i, 0);
        if (pCell && pCell->_pFrame)
            pCell->_pFrame->Update(fElapsedTime);
    }
    UpdateCellSizes();
}

void CTableFrame::SetTableDimensions(int iColumns, int iRows) {
    DeallocateTableData();  // with the old counts: the original has already lost them when it frees the columns
    _iColumnCount = iColumns;
    _iRowCount = iRows;
    AllocateTableData(iColumns, iRows);
    UpdateCellSizes();
}

void CTableFrame::AllocateTableData(int iColumns, int iRows) {
    if (_iColumnCount <= 0 || _iRowCount <= 0)
        return;
    DeallocateTableData();
    _pTableArray = new CTableCell *[static_cast<size_t>(iColumns)];
    for (int i = 0; i < iColumns; i++)
        _pTableArray[i] = new CTableCell[static_cast<size_t>(iRows)];
    _pColumnMinWidths = new float[static_cast<size_t>(iColumns)];
    _pColumnActualWidths = new float[static_cast<size_t>(iColumns)];
    _pRowMinHeights = new float[static_cast<size_t>(iRows)];
    _pRowActualHeights = new float[static_cast<size_t>(iRows)];
    for (int i = 0; i < _iColumnCount; i++)
        _pColumnMinWidths[i] = _pColumnActualWidths[i] = DEFAULT_CELL_WIDTH;
    for (int i = 0; i < _iRowCount; i++)
        _pRowMinHeights[i] = _pRowActualHeights[i] = DEFAULT_CELL_HEIGHT;
}

void CTableFrame::DeallocateTableData() {
    if (!_pTableArray)
        return;
    for (int i = 0; i < _iColumnCount; i++)
        delete[] _pTableArray[i];
    delete[] _pTableArray;
    delete[] _pColumnActualWidths;
    delete[] _pColumnMinWidths;
    delete[] _pRowActualHeights;
    delete[] _pRowMinHeights;
    _pTableArray = nullptr;
    _pColumnMinWidths = _pRowMinHeights = _pColumnActualWidths = _pRowActualHeights = nullptr;
}

void CTableFrame::UpdateCellSizes() {
    if (!_pTableArray)
        return;
    for (int i = 0; i < _iRowCount; i++)
        _pRowActualHeights[i] = _pRowMinHeights[i];
    for (int i = 0; i < _iColumnCount; i++)
        _pColumnActualWidths[i] = _pColumnMinWidths[i];
    for (int iRow = 0; iRow < _iRowCount; iRow++) {
        for (int iColumn = 0; iColumn < _iColumnCount; iColumn++) {
            CFrame *pFrame = _pTableArray[iColumn][iRow]._pFrame;
            if (!pFrame)
                continue;
            const float fWidth = pFrame->GetWidth(), fHeight = pFrame->GetHeight();
            if (fWidth > _pColumnActualWidths[iColumn])
                _pColumnActualWidths[iColumn] = fWidth;
            if (fHeight > _pRowActualHeights[iRow])
                _pRowActualHeights[iRow] = fHeight;
        }
    }
}

CTableFrame::CTableCell *CTableFrame::GetTableCell(int iColumn, int iRow) {
    if (iColumn < 0 || iRow < 0 || iColumn >= _iColumnCount || iRow >= _iRowCount)
        return nullptr;
    return &_pTableArray[iColumn][iRow];
}

float CTableFrame::GetWidth() {
    float fWidth = _vSize.x;
    for (int i = 0; i < _iColumnCount; i++)
        fWidth += _pColumnActualWidths[i];
    return fWidth;
}

float CTableFrame::GetHeight() {
    float fHeight = _vSize.y;
    for (int i = 0; i < _iRowCount; i++)
        fHeight += _pRowActualHeights[i];
    return fHeight;
}

int CTableFrame::GetRowCount() {
    return _iRowCount;  // inlined
}

int CTableFrame::GetColumnCount() {
    return _iColumnCount;  // inlined
}

CFrame *CTableFrame::CTableCell::GetFrame() {
    return _pFrame;  // inlined
}

void CTableFrame::CTableCell::SetFrame(CFrame *value) {
    _pFrame = value;  // inlined
}

CTableFrame::CTableCell::TAlignement CTableFrame::CTableCell::GetAlignment() {
    return _eAlignment;  // inlined
}

}  // namespace fswth
