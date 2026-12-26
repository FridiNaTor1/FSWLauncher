#pragma once
#include "fswth/fwd.h"
#include "fswth/script/debugmenu/CFrame.h"

namespace fswth {

class CTableFrame : public CFrame {
public:
    class CTableCell {
    public:
        enum TAlignement : int {
            CENTER,
        };

        CTableCell();
        ~CTableCell();
        CFrame *GetFrame();
        void SetFrame(CFrame *);
        CTableFrame::CTableCell::TAlignement GetAlignment();

        CFrame *_pFrame;
        CTableFrame::CTableCell::TAlignement _eAlignment;
    };

    CTableFrame(const CTableFrame &) = default;
    CTableFrame();
    virtual ~CTableFrame();
    virtual void Render(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) override;
    virtual void Update(float fElapsedTime) override;
    void SetTableDimensions(int iColumns, int iRows);
    int GetRowCount();
    int GetColumnCount();
    virtual float GetWidth() override;
    virtual float GetHeight() override;
    void AllocateTableData(int iColumns, int iRows);
    void DeallocateTableData();
    void UpdateCellSizes();
    CTableFrame::CTableCell *GetTableCell(int iColumn, int iRow);
    CTableFrame &operator=(const CTableFrame &) = default;

    int _iColumnCount;
    int _iRowCount;
    CTableFrame::CTableCell **_pTableArray;
    float *_pColumnMinWidths;
    float *_pRowMinHeights;
    float *_pColumnActualWidths;
    float *_pRowActualHeights;
};

}  // namespace fswth
