/**
 * Copyright © 2010-2015 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#ifndef __StNode_H__
#define __StNode_H__

#include <StTemplates/StArrayList.h>
#include <StTemplates/StQuickPointersSort.h>
#include <StStrings/StString.h>
#include <algorithm>

class StNode;

class StNode : public StArrayList<StNode*> {

        public:

    StNode(const StCString& theSubPath  = stCString(""),
           StNode*          theParent   = NULL,
           int              theNodeType = 0)
    : StArrayList<StNode*>(size_t(1)), parent(theParent), subPath(theSubPath), nodeType(theNodeType) {
        //
    }

    virtual ~StNode() {
        clear();
    }

    virtual StArrayList<StNode*>& clear() {
        for(size_t index = 0; index < size(); index++) {
            // call destructor for each element
            delete changeValue(index);
        }
        StArrayList<StNode*>::clear();
        return (*this);
    }

    StNode* getParent() const {
        return parent;
    }

    void reParent(StNode* theNewParent) {
        size_t aPos = 0;
        if(parent != NULL
        && parent->contains(this, aPos)) {
            parent->remove(aPos);
        }
        theNewParent->add(this);
        parent = theNewParent;
    }

    int getType() const {
        return nodeType;
    }

    virtual const StString& getSubPath() const {
        return subPath;
    }

    virtual void setSubPath(const StString& theSubPath) {
        this->subPath = theSubPath;
    }

    virtual StString getPath() const {
        if(getParent() == NULL) {
            return subPath;
        }

        const StString parentPath = getParent()->getPath();
        if(parentPath.isEmpty()) {
            return subPath;
        }

        return parentPath.isEndsWith(SYS_FS_SPLITTER)
             ? parentPath + subPath
             : parentPath + StString(SYS_FS_SPLITTER) + subPath;
    }

    bool operator==(const StNode& compare) const {
        return (this == &compare)
            || ((this->nodeType == compare.nodeType) && (this->getPath() == compare.getPath()));
    }

    bool operator!=(const StNode& compare) const {
        return !this->operator==(compare);
    }

    bool operator>(const StNode& compare) const {
        if(this == &compare) {
            return false;
        }
        if(this->nodeType == compare.nodeType) {
            return this->subPath > compare.subPath;
        } else {
            return (this->nodeType > compare.nodeType);
        }
    }

    bool operator<(const StNode& compare) const {
        if(this == &compare) {
            return false;
        }
        if(this->nodeType == compare.nodeType) {
            return this->subPath < compare.subPath;
        } else {
            return (this->nodeType < compare.nodeType);
        }
    }

    bool operator>=(const StNode& compare) const {
        if(this == &compare) {
            return true;
        }
        if(this->nodeType == compare.nodeType) {
            return this->subPath >= compare.subPath;
        } else {
            return this->nodeType > compare.nodeType;
        }
    }

    bool operator<=(const StNode& compare) const {
        if(this == &compare) {
            return true;
        }
        if(this->nodeType == compare.nodeType) {
            return this->subPath <= compare.subPath;
        } else {
            return this->nodeType < compare.nodeType;
        }
    }

    //virtual StString toString() const { return getPath(); }

    /**
     * Do array sort, from minimum to maximum element value.
     */
    void sort() {
        if (mySize > 0) {
            StQuickPointersSort<StNode*>::perform(myArray, 0, mySize - 1);
        }
    }

    /**
     * Do array sort with 'natural' ordering of items: sequences of decimal digits
     * are compared by their numeric value, so that 'item2' comes before 'item10'.
     * The rest of characters is compared by Unicode code point (same as StString::operator<).
     */
    void sortNatural() {
        if (mySize <= 0) {
            return;
        }

        std::sort(myArray, myArray + mySize,
                  [](const StNode* theLeft, const StNode* theRight) {
                      if (theLeft->nodeType != theRight->nodeType) {
                          return theLeft->nodeType < theRight->nodeType;
                      }
                      return compareNatural(theLeft->subPath, theRight->subPath) < 0;
                  });
    }

    /**
     * Compare two strings naturally: runs of decimal digits are compared by their numeric value,
     * other characters by Unicode code point (the same as StString::operator<).
     * @return negative value when theLeft is less, positive when greater, 0 when strings are equal.
     */
    static int compareNatural(const StString& theLeft, const StString& theRight) {
        StUtfIterator<stUtf8_t> anIterL(theLeft.toCString());
        StUtfIterator<stUtf8_t> anIterR(theRight.toCString());
        while (*anIterL != 0 && *anIterR != 0) {
            const bool isDigL = *anIterL >= '0' && *anIterL <= '9';
            const bool isDigR = *anIterR >= '0' && *anIterR <= '9';
            if (isDigL && isDigR) {
                const int aCmpRes = compareDigitRuns(anIterL, anIterR);
                if (aCmpRes != 0) {
                    return aCmpRes;
                }
                continue; // iterators have been advanced past the equal digit runs
            } else if (*anIterL != *anIterR) {
                return *anIterL < *anIterR ? -1 : 1;
            }
            ++anIterL;
            ++anIterR;
        }
        if (*anIterL != 0) {
            return 1;  // theLeft is longer
        } else if (*anIterR != 0) {
            return -1; // theRight is longer
        }
        return 0;
    }

        private:

    /**
     * Compare two maximal runs of decimal digits starting at the current iterator positions
     * by their numeric value, and advance the iterators past the runs.
     * Leading zeros are excluded from the value comparison (no overflow is possible),
     * numerically equal runs are ordered by fewer leading zeros first ("1" before "01").
     * @return negative value when the left number is less, positive when greater, 0 when equal.
     */
    static int compareDigitRuns(StUtfIterator<stUtf8_t>& theIterL,
                                StUtfIterator<stUtf8_t>& theIterR) {
        size_t aNbZerosL = 0;
        size_t aNbZerosR = 0;
        while (*theIterL == '0') {
            ++theIterL;
            ++aNbZerosL;
        }
        while (*theIterR == '0') {
            ++theIterR;
            ++aNbZerosR;
        }
        StUtfIterator<stUtf8_t> aSigL = theIterL; // first significant digit of the left run
        StUtfIterator<stUtf8_t> aSigR = theIterR; // first significant digit of the right run
        size_t aNbSigL = 0;
        size_t aNbSigR = 0;
        while (*theIterL >= '0' && *theIterL <= '9') {
            ++theIterL;
            ++aNbSigL;
        }
        while (*theIterR >= '0' && *theIterR <= '9') {
            ++theIterR;
            ++aNbSigR;
        }
        if (aNbSigL != aNbSigR) {
            // more significant digits - greater number
            return aNbSigL < aNbSigR ? -1 : 1;
        }
        for (size_t aDig = 0; aDig < aNbSigL; ++aDig, ++aSigL, ++aSigR) {
            if (*aSigL != *aSigR) {
                return *aSigL < *aSigR ? -1 : 1;
            }
        }
        return aNbZerosL == aNbZerosR
             ? 0
             : (aNbZerosL < aNbZerosR ? -1 : 1);
    }

    StNode*   parent;
    StString subPath;
    int     nodeType;

};

#endif //__StNode_H__
