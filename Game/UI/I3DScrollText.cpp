// I3DScrollText.cpp: implementation of the CI3DScrollText class.
//
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
static const char LOCAL_FILE[] = __FILE__;
/////////////////////////////////////////////////////////////////////////////////////
#include "I3DMain.h"
#include "I3DScrollText.h"
#include "../OwnedRender/E3Hud.h"
#include "hud_message_layout.h"
#include <cmath>
#include "../World/WorldClient.h"

// Width of a sign in a line together with the gap before its word.
static int IconAdvance(int nFontHeight) { return nFontHeight + (nFontHeight + 5) / 10; }
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
CI3DScrollText::CI3DScrollText(CInterface3D *pI, LPCSTR szText, CRect rect, float fDepth)
    : CI3DScrollBar(pI, rect, fDepth, 0, 20)
{
    AddSurface(dbgnew CI3DSurface(pI3D, rect));
    SetRect(rect);
    SetText(szText);
    SetPos(0);
    p_eAlign = AT_JUSTIFY;
}
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
CI3DScrollText::~CI3DScrollText()
{
    RemoveAllText();

    // Clear old lines
    for (int i = 0; i < m_aLines.GetSize(); i++)
        delete m_aLines[i];
    m_aLines.RemoveAll();
}
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
void CI3DScrollText::AddText(LPCSTR pszText)
{
    OwnedRender::E3MessageLayout(this);
    int nPos;
    int nOldRange, nNewRange;
    SetPosToEnd();
    GetPos(nPos);
    nOldRange = GetRange();
    AddLexems(CString(pszText));
    RecalculateRange();
    nNewRange = GetRange();
    SetPos(nPos + nNewRange - nOldRange);
}
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
void CI3DScrollText::SetText(LPCSTR pszText)
{
    OwnedRender::E3MessageLayout(this);
    RemoveAllText();
    AddLexems(CString(pszText));
    RecalculateRange();
    SetPos(0);
}
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
void CI3DScrollText::SetRect(CRect rect)
{
    SetTextLayout(rect, 1.f);
}
void CI3DScrollText::SetTextLayout(CRect rect, float textScale)
{
    if (!std::isfinite(textScale) || textScale < .5f || textScale > 3.f || rect.Width() <= 14 || rect.Height() <= 0)
        throw std::invalid_argument("Scroll text requires room for text and its scrollbar");
    // Allocate first: failed growth must not leave new hit/line rectangles
    // pointing beyond the old texture. Moving alone does not resize storage.
    CI3DSurface *pSurface = GetSurface(0);
    const bool surfaceChanged = pSurface && pSurface->SetRectForRedraw(rect, textScale);
    if (!surfaceChanged && GetRect() == rect && m_textScale == textScale && !m_rectText.IsRectEmpty()) return;

    CI3DScrollBar::SetRect(rect);
    m_textScale = textScale;
    m_rectText = CRect(owned::message_text_wrap(rect,textScale));
    RecalculateRange();
}
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
BOOL CI3DScrollText::Draw(CRenderer *pRend)
{
    OwnedRender::E3MessageLayout(this);
    int nPos;
    if (GetPos(nPos))
        DrawCurrentTextPart(nPos);

    return CI3DScrollBar::Draw(pRend);
}
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
void CI3DScrollText::DrawCurrentTextPart(int nPos)
{
#ifndef NOGETDC
    CI3DSurface *pSurface = GetSurface(0);
    CDC *pDC = pSurface->GetDC();
    pSurface->Clear();

    if (m_aLines.GetSize() <= 0)
    {
        pSurface->ReleaseDC();
        return;
    }

    int nHieght = 0;
    int i = 0;
    for (; i < m_aLines.GetSize() && nHieght < nPos; i++)
    {
        nHieght += m_aLines[i]->nHieght;
    }
    ASSERT(i < m_aLines.GetSize()); // Internal error, report to Epik

    int nLine = i - 1;
    if (nLine < 0)
        nLine = 0;
    int nIncriment = 0;
    if (nPos != 0)
        nIncriment = (nHieght - m_aLines[nLine]->nHieght) - nPos;

    int aFontHieght[NUM_TT_FONTS];
    for (i = 0; i < NUM_TT_FONTS; i++)
        aFontHieght[i] = pI3D->TextSize("W", i).cy;

    SBasicLexem *pCurLexem;
    int nFont = m_nBaseFont;
    COLORREF colorCurrent = RGB(228, 215, 167);
    if (m_aLexems[m_aLines[nLine]->nLexemIndex]->m_eType != LT_STYLE)
    {
        for (i = m_aLines[nLine]->nLexemIndex; i > 0; i--)
            if (m_aLexems[i]->m_eType == LT_STYLE)
            {
                pCurLexem = (SStyleLexem *)m_aLexems[i];
                colorCurrent = ((SStyleLexem *)pCurLexem)->colorText;
                nFont = ((SStyleLexem *)pCurLexem)->nFont;
                break;
            }
    }

    CRect rectLine, rectWord;
    rectLine = m_rectText;
    rectLine.top = nIncriment;
    nHieght = 0;

    do
    {
        rectLine.bottom = rectLine.top + m_aLines[nLine]->nHieght;

        int nLexem = m_aLines[nLine]->nLexemIndex;
        int nLastLexem;
        if (nLine == m_aLines.GetUpperBound())
            nLastLexem = static_cast<int>(m_aLexems.GetSize());
        else
            nLastLexem = m_aLines[nLine + 1]->nLexemIndex;

        int nSpace = 0;
        for (i = nLexem; i < nLastLexem; i++)
            if (m_aLexems[i]->m_eType == LT_WORD)
                nSpace += ((SWordLexem *)m_aLexems[i])->nLenght;

        if (p_eAlign == AT_LEFT ||
            (m_aLexems[nLastLexem - 1]->m_eType == LT_STYLE &&
             ((SStyleLexem *)m_aLexems[nLastLexem - 1])->isNewLine) ||
            nLastLexem - nLexem < 2 || nLastLexem == m_aLexems.GetSize())
            nSpace = aFontHieght[nFont] / 3;
        else
            nSpace = (m_rectText.Width() - nSpace) / (nLastLexem - nLexem - 1);

        rectWord = rectLine;
        bool bLineStarted = false;
        for (; nLexem < nLastLexem; nLexem++)
        {
            pCurLexem = m_aLexems[nLexem];
            switch (pCurLexem->m_eType)
            {
            case LT_WORD: {
                SWordLexem *pLexem = (SWordLexem *)pCurLexem;
                if (pLexem->bGlued && bLineStarted)
                    rectWord.left -= nSpace;
                bLineStarted = true;
                CRect rectText = rectWord;
                if (pLexem->nIcon >= 0)
                {
                    const CRect rectIcon(rectWord.TopLeft(), CSize(aFontHieght[nFont], aFontHieght[nFont]));
                    pSurface->DrawCombatIcon(rectIcon, pLexem->nIcon, colorCurrent);
                    rectText.left += IconAdvance(aFontHieght[nFont]);
                }
                if (!pLexem->szWord.IsEmpty())
                    pSurface->DrawText(pLexem->szWord, rectText, nFont, colorCurrent, DT_LEFT);
                rectWord.left += pLexem->nLenght + nSpace;
            }
            break;
            case LT_STYLE: {
                SStyleLexem *pLexem = (SStyleLexem *)pCurLexem;
                colorCurrent = pLexem->colorText;
                nFont = pLexem->nFont;
            }
            break;
            }
        }

        nHieght += m_aLines[nLine]->nHieght;
        rectLine.top += m_aLines[nLine]->nHieght;
        nLine++;
    } while ((nHieght < m_rectText.Height() - nIncriment) && nLine < m_aLines.GetSize());

    pSurface->ReleaseDC();
#endif // NOGETDC
}
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
void CI3DScrollText::RemoveAllText()
{
    for (int i = 0; i < m_aLexems.GetSize(); i++)
        delete m_aLexems[i];
    m_aLexems.RemoveAll();
}
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
void CI3DScrollText::AddLexems(const CString &szText)
{
    CString szLexem;
    COLORREF colorCurrent = RGB(228, 215, 167);
    int nCurFont = m_nBaseFont;
    ELexemType nLexemType;
    SBasicLexem *pCurLexem;

    bool bIconBefore = false; // the previous word has a sign

    for (int nTextPos = 0; nTextPos < szText.GetLength() && nTextPos != -1;)
    {
        pCurLexem = NULL;
        bool bGlued = nTextPos > 0;
        do
        {
            if (szText[nTextPos] == ' ' || szText[nTextPos] == '\t' || szText[nTextPos] == '\n')
                bGlued = false;
            nTextPos = NextLexem(szText, nTextPos, szLexem);
            nLexemType = LT_UNKNOW;

            if (nTextPos == -1)
                break;

            if (szLexem.GetLength())
            {
                // Check for right special symbols
                if (szLexem[0] == '\n' ||
                    (szLexem[0] == '\a' && (szLexem[1] == 'C' || szLexem[1] == 'F')))
                {
                    nLexemType = LT_STYLE;
                    if (!pCurLexem)
                    {
                        pCurLexem = dbgnew SStyleLexem(nCurFont);
                        ((SStyleLexem *)pCurLexem)->nFont = nCurFont;
                        ((SStyleLexem *)pCurLexem)->colorText = colorCurrent;
                        ((SStyleLexem *)pCurLexem)->isNewLine = false;
                    }

                    if (szLexem[0] == '\n')
                        ((SStyleLexem *)pCurLexem)->isNewLine = true;
                    else
                        switch (szLexem[1])
                        {
                        case 'C':
                            ASSERT(szLexem.GetLength() == 5); // Wrong \aCrgb format
                            ((SStyleLexem *)pCurLexem)->colorText = RGB(szLexem[2], szLexem[3],
                                                                        szLexem[4]);
                            colorCurrent = ((SStyleLexem *)pCurLexem)->colorText;
                            break;

                        case 'F':
                            ASSERT(szLexem.GetLength() == 3); // Wrong \aFn format
                            ((SStyleLexem *)pCurLexem)->nFont = szLexem[2] - '0';
                            ((SStyleLexem *)pCurLexem)->isNewLine = m_aLexems.GetSize() != 0;
                            nCurFont = szLexem[2] - '0';
                            break;
                        }
                }
                else
                    nLexemType = LT_WORD;
            }
        } while (nLexemType == LT_STYLE && nTextPos < szText.GetLength());

        if (pCurLexem)
            m_aLexems.Add(pCurLexem); // Add style lexem

        if (nLexemType == LT_WORD)
        {
            SWordLexem *pWord = dbgnew SWordLexem;
            if (szLexem[0] == '\a') // \aIn and the word written right after it
            {
                pWord->nIcon = szLexem[2] - '0';
                pWord->nLenght = IconAdvance(pI3D->TextSize("W", nCurFont).cy);
                szLexem = szLexem.Mid(3);
            }
            if (!szLexem.IsEmpty())
                pWord->nLenght += pI3D->TextSize(szLexem, nCurFont).cx;
            pWord->szWord = szLexem;
            // Only around signs: older texts rely on the space that a change of colour gives.
            pWord->bGlued = bGlued && (bIconBefore || pWord->nIcon >= 0);
            bIconBefore = pWord->nIcon >= 0;
            m_aLexems.Add(pWord); // Add word lexem
        }
    }
}
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
int CI3DScrollText::NextLexem(const CString &szText, int nStart, CString &szLexem)
{
    int nLastPos = 1; // an unknown special symbol is skipped as one character

    // Skip spaces
    for (; nStart < szText.GetLength() && (szText[nStart] == ' ' || szText[nStart] == '\t');
         nStart++)
        ;

    if (nStart >= szText.GetLength())
        return -1;

    // Extract lexem
    CString szTemp = CString(szText.operator LPCSTR() + nStart);
    if (szTemp[0] == '\a')
    {
        if (szTemp[1] == 'F')
            nLastPos = 3;
        else if (szTemp[1] == 'C')
            nLastPos = 5;
        else if (szTemp[1] == 'I')
        {
            // The icon keeps the following word: a line never breaks between them.
            const int nWord = szTemp.Mid(3).FindOneOf(" \t\a\n");
            nLastPos = nWord < 0 ? -1 : 3 + nWord;
        }
        else
            ReportError("ScrollText::Incorrect special symbol '%c'", szTemp[1]);
    }
    else if (szTemp[0] == '\n')
        nLastPos = 1;
    else
        nLastPos = szTemp.FindOneOf(" \t\a\n");

    if (nLastPos == -1)
        nLastPos = szTemp.GetLength();

    szLexem = szTemp.Left(nLastPos);

    return nLastPos + nStart;
}
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
void CI3DScrollText::RecalculateRange()
{
    int nMaxWidth = m_rectText.Width();
    int nWidth;
    int nHieght = 0;
    int nFont = m_nBaseFont;

    int aFontHieght[NUM_TT_FONTS];
    for (int i = 0; i < NUM_TT_FONTS; i++)
        aFontHieght[i] = pI3D->TextSize("W", i).cy;

    // Clear old lines
    for (int i = 0; i < m_aLines.GetSize(); i++)
        delete m_aLines[i];
    m_aLines.RemoveAll();

    for (int i = 0; i < m_aLexems.GetSize(); i++)
    {
        nWidth = 0;

        SScrollTextLine *pLine = dbgnew SScrollTextLine;
        pLine->nHieght = aFontHieght[nFont];
        pLine->nLexemIndex = i;
        m_aLines.Add(pLine);

        for (; i < m_aLexems.GetSize() && nWidth < nMaxWidth; i++)
            switch (m_aLexems[i]->m_eType)
            {
            case LT_WORD: {
                SWordLexem *pWord = (SWordLexem *)m_aLexems[i];
                nWidth += pWord->nLenght + (pWord->bGlued ? 0 : aFontHieght[nFont] / 3); // Word lenght + minimum space
                if (nWidth >= nMaxWidth)
                {
                    // Signs written together move to the next line together.
                    int nFirst = i;
                    for (int n = i; n > pLine->nLexemIndex; n--)
                    {
                        if (m_aLexems[n]->m_eType != LT_WORD)
                            continue;
                        nFirst = n;
                        if (!((SWordLexem *)m_aLexems[n])->bGlued)
                            break;
                    }
                    if (nFirst > pLine->nLexemIndex && !((SWordLexem *)m_aLexems[nFirst])->bGlued)
                        i = nFirst;
                    if (pLine->nLexemIndex != i)
                        i--;
                    nHieght += aFontHieght[nFont];
                    goto EndFor;
                }
            }
            break;
            case LT_STYLE: {
                SStyleLexem *pWord = (SStyleLexem *)m_aLexems[i];
                if (pWord->isNewLine)
                {
                    nHieght += aFontHieght[nFont];
                    nFont = pWord->nFont;
                    ASSERT(nWidth); // Кто-то хочет вывести пустую строку

                    goto EndFor;
                }
            }
            break;
            }
        nHieght += aFontHieght[nFont];
    EndFor:;
    }

    SetRange(nHieght - m_rectText.Height());
}
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
