// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "Columns.h"

#include <ControlLook.h>

#include <cmath>
#include <set>


Cell::Cell(const char* t)
	:
	text(t),
	value(NAN)
{
}


bool
ValueField::Set(const Cell& cell)
{
	bool sameValue = (std::isnan(cell.value) && std::isnan(fCell.value))
		|| cell.value == fCell.value;
	if (sameValue && cell.text == fCell.text)
		return false;
	fCell = cell;
	return true;
}


ValueColumn::ValueColumn(const char* title, float width, alignment align)
	:
	BColumn(width, 20, 2000, align),
	fTitle(title)
{
}


void
ValueColumn::DrawText(const char* text, BView* parent, BRect rect)
{
	BString truncated(text);
	parent->TruncateString(&truncated, B_TRUNCATE_END, rect.Width() - 16);
	font_height fh;
	parent->GetFontHeight(&fh);
	float width = parent->StringWidth(truncated);
	float x = rect.left + 8;
	if (Alignment() == B_ALIGN_RIGHT)
		x = rect.right - 8 - width;
	else if (Alignment() == B_ALIGN_CENTER)
		x = rect.left + (rect.Width() - width) / 2;
	float y = rect.top + (rect.Height() - (fh.ascent + fh.descent)) / 2 + fh.ascent;
	parent->DrawString(truncated, BPoint(x, floorf(y)));
}


void
ValueColumn::DrawTitle(BRect rect, BView* parent)
{
	DrawText(fTitle, parent, rect);
}


void
ValueColumn::GetColumnName(BString* into) const
{
	*into = fTitle;
}


void
ValueColumn::DrawField(BField* field, BRect rect, BView* parent)
{
	DrawText(static_cast<ValueField*>(field)->Value().text, parent, rect);
}


int
ValueColumn::CompareFields(BField* a, BField* b)
{
	const Cell& ca = static_cast<ValueField*>(a)->Value();
	const Cell& cb = static_cast<ValueField*>(b)->Value();
	if (std::isnan(ca.value) || std::isnan(cb.value))
		return ca.text.ICompare(cb.text);
	return ca.value < cb.value ? -1 : ca.value > cb.value ? 1 : 0;
}


float
ValueColumn::GetPreferredWidth(BField* field, BView* parent) const
{
	return parent->StringWidth(static_cast<ValueField*>(field)->Value().text) + 20;
}


bool
ValueColumn::AcceptsField(const BField* field) const
{
	return dynamic_cast<const ValueField*>(field) != NULL;
}


ProgressColumn::ProgressColumn(const char* title, float width)
	:
	ValueColumn(title, width, B_ALIGN_CENTER)
{
}


void
ProgressColumn::DrawField(BField* field, BRect rect, BView* parent)
{
	const Cell& cell = static_cast<ValueField*>(field)->Value();
	BRect bar = rect.InsetByCopy(4, 3);
	rgb_color base = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color fill = ui_color(B_STATUS_BAR_COLOR);
	float done = std::isnan(cell.value) ? 0 : cell.value;
	be_control_look->DrawStatusBar(parent, bar, bar, base, fill,
		bar.left + bar.Width() * done);
	parent->SetHighColor(ui_color(B_PANEL_TEXT_COLOR));
	parent->SetDrawingMode(B_OP_OVER);
	DrawText(cell.text, parent, rect);
}


KeyedList::KeyedList(const char* name)
	:
	BColumnListView(name, B_NAVIGABLE, B_PLAIN_BORDER, false)
{
	SetSelectionMode(B_MULTIPLE_SELECTION_LIST);
}


void
KeyedList::Sync(const std::vector<RowData>& rows)
{
	std::set<std::string> keep;
	for (const RowData& data : rows) {
		keep.insert(data.key);
		auto it = fRows.find(data.key);
		if (it == fRows.end()) {
			BRow* row = new BRow();
			for (const Cell& cell : data.cells)
				row->SetField(new ValueField(cell), row->CountFields());
			fRows[data.key] = row;
			AddRow(row);
			continue;
		}
		bool changed = false;
		for (size_t i = 0; i < data.cells.size(); i++)
			changed |= static_cast<ValueField*>(it->second->GetField(i))->Set(data.cells[i]);
		if (changed)
			UpdateRow(it->second);
	}
	for (auto it = fRows.begin(); it != fRows.end();) {
		if (keep.count(it->first)) {
			++it;
			continue;
		}
		RemoveRow(it->second);
		delete it->second;
		it = fRows.erase(it);
	}
}


std::vector<std::string>
KeyedList::SelectedKeys()
{
	std::vector<std::string> keys;
	for (BRow* row = CurrentSelection(); row != NULL; row = CurrentSelection(row)) {
		for (const auto& [key, r] : fRows) {
			if (r == row) {
				keys.push_back(key);
				break;
			}
		}
	}
	return keys;
}


void
KeyedList::Clear()
{
	BColumnListView::Clear();
	for (auto& [key, row] : fRows)
		delete row;
	fRows.clear();
}
