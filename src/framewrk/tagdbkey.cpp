/*
@Copyright Looking Glass Studios, Inc.
1996,1997,1998,1999,2000 Unpublished Work.
*/

// $Header: r:/t2repos/thief2/src/framewrk/tagdbkey.cpp,v 1.3 1998/10/05 17:28:21 mahk Exp $

/* ----- /-/-/-/-/-/-/-/-/ <<< (((((( /\ )))))) >>> \-\-\-\-\-\-\-\-\ ----- *\
   tagdbkey.cpp

   This is the atomic object for organizing our tree.

\* ----- \-\-\-\-\-\-\-\-\ <<< (((((( \/ )))))) >>> /-/-/-/-/-/-/-/-/ ----- */

#include <tagdbkey.h>


// Must be last header 
#include <dbmem.h>



BOOL cTagDBKey::Match(const cTagDBInputTag *pTag) const
{
   tTagDBKeyValue Value = pTag->m_KeyValue;

   if ((pTag->m_iFlags) & kTagDBInputFlagEnum) {

      if (Enum(0) == Value)
         return TRUE;

      if (Enum(1) == kTagDBKeyEnumUnused)
         return FALSE;
      if (Enum(1) == Value)
         return TRUE;

      if (Enum(2) == kTagDBKeyEnumUnused)
         return FALSE;
      if (Enum(2) == Value)
         return TRUE;

      if (Enum(3) == kTagDBKeyEnumUnused)
         return FALSE;
      if (Enum(3) == Value)
         return TRUE;

      if (Enum(4) == kTagDBKeyEnumUnused)
         return FALSE;
      if (Enum(4) == Value)
         return TRUE;

      if (Enum(5) == kTagDBKeyEnumUnused)
         return FALSE;
      if (Enum(5) == Value)
         return TRUE;

      if (Enum(6) == kTagDBKeyEnumUnused)
         return FALSE;
      if (Enum(6) == Value)
         return TRUE;

      if (Enum(7) == kTagDBKeyEnumUnused)
         return FALSE;
      if (Enum(7) == Value)
         return TRUE;

      return FALSE;

   } else {
      // regular old integer case
      if ((Value >= m_KeyMin) && (Value <= m_KeyMax))
         return TRUE;
      else
         return FALSE;
   }
}

