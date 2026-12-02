// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// BColumnListView pieces shared by the torrent list and the detail tabs: a field
// that shows text but sorts by number, a progress bar column, and a list whose
// rows are synced by key every refresh.
#pragma once

#include <ColumnListView.h>
#include <String.h>

#include <map>
#include <string>
#include <vector>

struct Cell {
	BString text;
	double value;                  // sort key; NaN sorts by text
	Cell(const char* t = "");
	Cell(const char* t, double v) : text(t), value(v) {}
	Cell(const std::string& t, double v) : text(t.c_str()), value(v) {}
};

class ValueField : public BField {
public:
	ValueField(const Cell& cell) : fCell(cell) {}
	const Cell& Value() const { return fCell; }
	bool Set(const Cell& cell);    // true if it changed
private:
	Cell fCell;
};

// BTitledColumn without ColumnTypes.h, which drags in the locale kit and ICU
class ValueColumn : public BColumn {
public:
	ValueColumn(const char* title, float width, alignment align = B_ALIGN_LEFT);
	void DrawTitle(BRect rect, BView* parent) override;
	void GetColumnName(BString* into) const override;
	void DrawField(BField* field, BRect rect, BView* parent) override;
	int CompareFields(BField* a, BField* b) override;
	float GetPreferredWidth(BField* field, BView* parent) const override;
	bool AcceptsField(const BField* field) const override;
protected:
	void DrawText(const char* text, BView* parent, BRect rect);
private:
	BString fTitle;
};

class ProgressColumn : public ValueColumn {  // value is 0…1
public:
	ProgressColumn(const char* title, float width);
	void DrawField(BField* field, BRect rect, BView* parent) override;
};

struct RowData {
	std::string key;
	std::vector<Cell> cells;       // one per column, in the order they were added
};

class KeyedList : public BColumnListView {
public:
	KeyedList(const char* name);
	void Sync(const std::vector<RowData>& rows); // add, update, remove
	std::vector<std::string> SelectedKeys();
	void Clear();
private:
	std::map<std::string, BRow*> fRows;
};
