// SPDX-License-Identifier: GPL-3.0-only
// The framework's table of text cells, the model of an iDrive list (raListModel), as the head unit's framework
// libraries lay it out. The layout follows myNBT-iD4-Apps 1.3 (platform/idrive/data_table.hpp), whose Fault memory
// and Classic screens fill their lists this way. Added by NBT Dash, 2026-12.
//
// The framework owns the cells: it copies one through clone() and frees it through the virtual destructor, so a cell
// is made with new and given to the table, which clear() empties. This is the one place the page allocates, and only
// while it fills a list (the framework's own rule for list models).
#ifndef PLATFORM_IDRIVE_DATA_TABLE_HPP
#define PLATFORM_IDRIVE_DATA_TABLE_HPP
#include "platform/idrive/idrive_framework.hpp"
#include <stdlib.h>

namespace bmw {
class Variant {
public:
    class IObjectContainer {
    public:
        virtual ~IObjectContainer() {}
        virtual unsigned type() const = 0;
        virtual IObjectContainer* clone() const = 0;
    };
    IObjectContainer* impl;
};

// a text cell: type 34 is the framework's BasicString<char>
class TextCell : public Variant::IObjectContainer {
public:
    explicit TextCell(const char* text) : text_(text) {}
    virtual ~TextCell() {}
    // no memory: a null cell, not the throwing operator new, which would end HmiMain3D
    static void* operator new(size_t size) throw() { return malloc(size); }
    static void operator delete(void* cell) throw() { free(cell); }
    virtual unsigned type() const { return 34; }
    virtual IObjectContainer* clone() const { return new TextCell(text_.data()); }
private:
    BasicString<char> text_;
};

// one column: the framework's map from row to cell, which the framework fills and frees
template<class Key, class Value> class Map {
public:
    Map() : buckets_(0), modulus_(17), size_(0), unused_(0), pool_(0), chunk_(10) {}
private:
    void* buckets_;
    unsigned modulus_, size_, unused_;
    void* pool_;
    unsigned chunk_;
};

class DataTableBase {
public:
    DataTableBase(Map<unsigned, Variant>* columns, unsigned count);
    Variant& at(unsigned row, unsigned column) const;   // makes the cell when it is missing
    void clear();
private:
    DataTableBase(const DataTableBase&);   // the cells have one owner
    DataTableBase& operator=(const DataTableBase&);
    Map<unsigned, Variant>* columns_;
    unsigned count_;
};

template<int Columns> class DataTable : public DataTableBase {
public:
    DataTable() : DataTableBase(columns_, Columns) {}
    ~DataTable() { clear(); }
    void put(unsigned row, unsigned column, const char* text) {
        if (column >= unsigned(Columns)) return;   // at() asserts on it
        Variant& cell = at(row, column);
        delete cell.impl;
        cell.impl = new TextCell(text);
    }
private:
    Map<unsigned, Variant> columns_[Columns];
};
}
#endif
