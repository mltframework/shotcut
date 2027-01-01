/*****************************************************************************
 * 
 * Copyright 2016 Varol Okan. All rights reserved.
 * Copyright (c) 2020-2026 Meltytech, LLC
 * 
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 * 
 *     http://www.apache.org/licenses/LICENSE-2.0
 * 
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 * 
 ****************************************************************************/

// Tool for loading mpeg4 files and manipulating atoms.
#include <string.h>
#include <algorithm>
#include <iostream>
#include <limits>
#include <vector>

#include "constants.h"
#include "box.h"

namespace {

bool hasValidIndexCount(const Box *box, bool bigMode, uint32_t count)
{
  constexpr uint64_t kIndexHeaderSize = 8;
  const uint64_t entrySize = bigMode ? sizeof(uint64_t) : sizeof(uint32_t);
  return box->m_iContentSize >= kIndexHeaderSize
      && count <= (box->m_iContentSize - kIndexHeaderSize) / entrySize;
}

bool hasIndexHeader(const Box *box)
{
  return box->m_iContentSize >= 8;
}

void setCopyFailed(std::fstream &fsIn, std::fstream &fsOut)
{
  fsIn.setstate(std::ios::failbit);
  fsOut.setstate(std::ios::failbit);
}

} // namespace

Box::Box ( )
{
  memset ( (char *)m_name, ' ', sizeof ( m_name ) );
  m_iType         = constants::Box;
  m_iPosition     = 0;
  m_iHeaderSize   = 0;
  m_iContentSize  = 0;
  m_pContents     = NULL;
}

Box::~Box ( )
{
  delete[] m_pContents;
  m_pContents = NULL;
  m_iContentSize = m_iHeaderSize = m_iPosition = 0;
}

double Box::readDouble ( std::fstream &fs )
{
  union {
    double  fVal;
    int64_t iVal;
    char bytes[8];
  } buf;
  fs.read ( buf.bytes, 8 );
  // BigEndian to Host
  buf.iVal = be64toh ( buf.iVal );
  return buf.fVal;
}

uint8_t Box::readUint8 ( std::fstream &fs )
{
  union {
    uint8_t iVal;
    char bytes[1];
  } buf;
  fs.read ( buf.bytes, 1 );
  // BigEndian to Host
  return buf.iVal; //be8toh ( buf.iVal );
}

int8_t Box::readInt8 ( std::fstream &fs )
{
  union {
    int8_t iVal;
    char bytes[1];
  } buf;
  fs.read ( buf.bytes, 1 );
  // BigEndian to Host
  return buf.iVal; //be8toh ( buf.iVal );
}

int16_t Box::readInt16 ( std::fstream &fs )
{
  union {
    int16_t iVal;
    char bytes[2];
  } buf;
  fs.read ( buf.bytes, 2 );
  // BigEndian to Host
  return be16toh ( buf.iVal );
}

int32_t Box::readInt32 ( std::fstream &fs )
{
  union {
    int32_t iVal;
    char bytes[4];
  } buf;
  fs.read ( buf.bytes, 4 );
  // BigEndian to Host
  return be32toh ( buf.iVal );
}

uint32_t Box::readUint32 ( std::fstream &fs )
{
  union {
    uint32_t iVal;
    char bytes[4];
  } buf;
  fs.read ( buf.bytes, 4 );
  // BigEndian to Host
  return be32toh ( buf.iVal );
}

uint64_t Box::readUint64 ( std::fstream &fs )
{
  union {
    uint64_t iVal;
    char bytes[8];
  } buf;
  fs.read ( buf.bytes, 8 );
  // BigEndian to Host
  return be64toh ( buf.iVal );
}

void Box::writeUint8 ( std::fstream &fs, uint8_t iVal )
{
  union {
    uint8_t iVal;
    char bytes[1];
  } buf;
  buf.iVal = iVal; // htobe8 ( iVal );
  fs.write ( (char *)buf.bytes, 1 );
}

void Box::writeInt16 ( std::fstream &fs, int16_t iVal )
{
  union {
    int16_t iVal;
    char bytes[2];
  } buf;
  buf.iVal = htobe16 ( iVal );
  fs.write ( (char *)buf.bytes, 2 );
}

void Box::writeInt32 ( std::fstream &fs, int32_t iVal )
{
  union {
    int32_t iVal;
    char bytes[4];
  } buf;
  buf.iVal = htobe32 ( iVal );
  fs.write ( (char *)buf.bytes, 4 );
}

void Box::writeUint32 ( std::fstream &fs, uint32_t iVal )
{
  union {
    uint32_t iVal;
    char bytes[4];
  } buf;
  buf.iVal = htobe32 ( iVal );
  fs.write ( (char *)buf.bytes, 4 );
}

void Box::writeUint64 ( std::fstream &fs, uint64_t iVal )
{
  union {
    uint64_t iVal;
    char bytes[8];
  } buf;
  buf.iVal = htobe64 ( iVal );
  fs.write ( (char *)buf.bytes, 8 );
}

const char *Box::name ( )
{
  static char name[5];
  memcpy ( name, m_name, 4 );
  name[4] = 0;
  return name;
}

Box *Box::load ( std::fstream &fs, uint64_t iPos, uint64_t iEnd )
{
  // Loads the box located at a position in a mp4 file
  //
//  if ( iPos < 1 ) // iPos is None:
//       iPos = fs.tellg ( );

  uint32_t iHeaderSize = 0;
  uint64_t iSize = 0LL;
  char name[4];

  if ( iPos > iEnd || iEnd - iPos < 8 )  {
    std::cerr << "Error, truncated box header at " << iPos << std::endl;
    return NULL;
  }

  fs.seekg ( static_cast<std::streamoff>(iPos) );
  iHeaderSize = 8;
  iSize = (uint64_t)readUint32 ( fs );
  fs.read  ( name, 4 );
  if ( ! fs )  {
    std::cerr << "Error, failed to read box header at " << iPos << std::endl;
    return NULL;
  }

  if ( iSize == 1 )  {
    if ( iEnd - iPos < 16 )  {
      std::cerr << "Error, truncated extended box header at " << iPos << std::endl;
      return NULL;
    }
    iSize = readUint64 ( fs );
    iHeaderSize = 16;
  } else if ( iSize == 0 ) {
    iSize = iEnd - iPos;
  }
  if ( ! fs || iSize < iHeaderSize || iSize > (iEnd - iPos) )  {
    std::cerr << "Error, invalid size " << iSize << " in " << name << " at " << iPos << std::endl;
    return NULL;
  }

  Box *pNewBox = new Box ( );
  memcpy ( pNewBox->m_name, name, sizeof ( name ) );
  pNewBox->m_iPosition    = iPos;
  pNewBox->m_iHeaderSize  = iHeaderSize;
  pNewBox->m_iContentSize = iSize - iHeaderSize;
  pNewBox->m_pContents = NULL;
  return pNewBox;
}

int32_t Box::type ( )
{
  return m_iType;
}

void Box::clear ( std::vector<Box *> &list )
{
  std::vector<Box *>::iterator it = list.begin ( );
  while (it != list.end ( ) )  {
    delete *it++;
  }

  list.clear ( );
}

uint64_t Box::content_start ( ) const
{
  return m_iPosition + m_iHeaderSize;
}

uint32_t Box::outputHeaderSize ( ) const
{
  if ( m_iHeaderSize == 16 || m_iContentSize > std::numeric_limits<uint32_t>::max() - 8 )
    return 16;
  return m_iHeaderSize;
}

uint64_t Box::inputSize ( ) const
{
  return m_iHeaderSize + m_iContentSize;
}

void Box::save ( std::fstream &fsIn, std::fstream &fsOut, int64_t iDelta, const std::atomic<bool> *cancel )
{
  // Save box contents prioritizing set contents.
  // iDelta = index update amount
  if ( cancel && cancel->load() ) {
    setCopyFailed ( fsIn, fsOut );
    return;
  }
  const uint32_t outHdr = outputHeaderSize ( );
  const uint64_t iBoxSize = size ( );
  if ( outHdr == 16 )  {
    writeUint32 ( fsOut, 1 );
    fsOut.write ( m_name, 4 );
    writeUint64 ( fsOut, iBoxSize );
  }
  else if ( outHdr == 8 )  {
    writeUint32 ( fsOut, static_cast<uint32_t>(iBoxSize) );
    fsOut.write ( m_name,  4 );
  }

  if ( content_start ( ) )
    fsIn.seekg ( static_cast<std::streamoff>(content_start ( )) );

  if ( memcmp ( m_name, constants::TAG_STCO, 4 ) == 0 )
    stco_copy ( fsIn, fsOut, this, iDelta );
  else if ( memcmp ( m_name, constants::TAG_CO64, 4 ) == 0 )
    co64_copy ( fsIn, fsOut, this, iDelta );
  else if ( m_pContents )
    fsOut.write ( (char *)m_pContents, static_cast<std::streamsize>(m_iContentSize) );
  else
    tag_copy ( fsIn, fsOut, m_iContentSize, cancel );
}

void Box::set ( uint8_t *pNewContents, uint64_t iSize )
{
  // sets / overwrites the box contents.
  m_pContents = pNewContents;
  m_iContentSize = iSize;
}

uint64_t Box::size ( ) const
{
  return outputHeaderSize ( ) + m_iContentSize;
}

void Box::print_structure ( const char *pIndent )
{
  std::cout << "{" << pIndent << "}" << "{" << name ( ) << "} ";
  std::cout << "[{" << m_iHeaderSize << "}, {" << m_iContentSize << "}]" << std::endl; 
}

void Box::tag_copy ( std::fstream &fsIn, std::fstream &fsOut, uint64_t iSize, const std::atomic<bool> *cancel )
{
  // Copies a block of data from fsIn to fsOut in 8 MB chunks.
  constexpr uint64_t block_size = 8ULL * 1024ULL * 1024ULL;
  std::vector<char> buffer ( static_cast<size_t>(std::min(iSize, block_size)) );
  while ( iSize > 0 )  {
    if ( cancel && cancel->load() ) {
      setCopyFailed ( fsIn, fsOut );
      return;
    }
    const uint64_t chunk = std::min ( iSize, block_size );
    fsIn.read   ( buffer.data(), static_cast<std::streamsize>(chunk) );
    const std::streamsize bytesRead = fsIn.gcount ( );
    fsOut.write ( buffer.data(), bytesRead );
    if ( static_cast<uint64_t>(bytesRead) != chunk || !fsOut ) {
      setCopyFailed ( fsIn, fsOut );
      return;
    }
    iSize -= chunk;
  }
}

namespace {

bool applyOffsetDelta64(uint64_t base, int64_t delta, uint64_t &out)
{
  if (delta >= 0) {
    const uint64_t add = static_cast<uint64_t>(delta);
    if (base > std::numeric_limits<uint64_t>::max() - add)
      return false;
    out = base + add;
    return true;
  }
  const uint64_t sub = static_cast<uint64_t>(-(delta + 1)) + 1;
  if (base < sub)
    return false;
  out = base - sub;
  return true;
}

} // namespace

void Box::index_copy ( std::fstream &fsIn, std::fstream &fsOut, Box *pBox, bool bBigMode, int64_t iDelta )
{
  // Update and copy index table for stco/co64 files.
  // pBox: box, stco/co64 box to copy.
  // bBigMode: if true == BigEndian Uint64, else BigEndian Uint32
  // iDelta: int64, offset change for index entries.
  std::fstream &fs = fsIn;
  if ( ! hasIndexHeader ( pBox ) ) {
    std::cerr << "Error: index table is missing its header." << std::endl;
    setCopyFailed ( fsIn, fsOut );
    return;
  }

  if ( ! pBox->m_pContents )
    fs.seekg ( static_cast<std::streamoff>(pBox->content_start ( )) );
  else  {
    //fs = StringIO.StringIO ( box->m_pContents );
    return index_copy_from_contents ( fsOut, pBox, bBigMode, iDelta );
  }

  uint32_t iHeader = readUint32 ( fs );
  uint32_t iValues = readUint32 ( fs );

  if ( ! hasValidIndexCount ( pBox, bBigMode, iValues ) ) {
    std::cerr << "Error: index table exceeds box bounds." << std::endl;
    setCopyFailed ( fsIn, fsOut );
    return;
  }
 
  writeUint32 ( fsOut, iHeader );
  writeUint32 ( fsOut, iValues );
  if ( bBigMode )  {
    for ( auto i = 0U; i<iValues; i++ )  {
      uint64_t iVal = 0;
      if ( ! applyOffsetDelta64 ( readUint64 ( fsIn ), iDelta, iVal ) ) {
        std::cerr << "Error: co64 offset overflow or underflow." << std::endl;
        setCopyFailed ( fsIn, fsOut );
        return;
      }
      writeUint64 ( fsOut, iVal );
    }
  }
  else  {
    for ( auto i = 0U; i<iValues; i++ )  {
      uint64_t iVal = 0;
      if ( ! applyOffsetDelta64 ( readUint32 ( fsIn ), iDelta, iVal )
           || iVal > std::numeric_limits<uint32_t>::max() ) {
        std::cerr << "Error: stco offset overflow." << std::endl;
        setCopyFailed ( fsIn, fsOut );
        return;
      }
      writeUint32 ( fsOut, static_cast<uint32_t>(iVal) );
    }
  }
}

uint32_t Box::uint32FromCont ( uint64_t &iIDX )
{
  union {
    uint32_t iVal;
    char bytes[4];
  } buf;
  memcpy ( buf.bytes, (char *)&m_pContents[iIDX], 4 );
  iIDX += 4;
  return be32toh ( buf.iVal );
}

uint64_t Box::uint64FromCont ( uint64_t &iIDX )
{
  union {
    uint64_t iVal;
    char bytes[8];
  } buf;
  memcpy ( buf.bytes, (char *)&m_pContents[iIDX], 8 );
  iIDX += 8;
  return be64toh ( buf.iVal );
}

void Box::index_copy_from_contents ( std::fstream &fsOut, Box *pBox, bool bBigMode, int64_t iDelta )
{
  if ( ! hasIndexHeader ( pBox ) ) {
    std::cerr << "Error: index table is missing its header." << std::endl;
    fsOut.setstate(std::ios::failbit);
    return;
  }

  uint64_t iIDX = 0;

  uint32_t iHeader = uint32FromCont ( iIDX );
  uint32_t iValues = uint32FromCont ( iIDX );

  if ( ! hasValidIndexCount ( pBox, bBigMode, iValues ) ) {
    std::cerr << "Error: index table exceeds box bounds." << std::endl;
    fsOut.setstate(std::ios::failbit);
    return;
  }

  writeUint32 ( fsOut, iHeader );
  writeUint32 ( fsOut, iValues );
  if ( bBigMode )  {
    for ( auto i = 0U; i<iValues; i++ )  {
      uint64_t iVal = 0;
      if ( ! applyOffsetDelta64 ( uint64FromCont ( iIDX ), iDelta, iVal ) ) {
        std::cerr << "Error: co64 offset overflow or underflow." << std::endl;
        fsOut.setstate(std::ios::failbit);
        return;
      }
      writeUint64 ( fsOut, iVal );
    }
  }
  else  {
    for ( auto i = 0U; i<iValues; i++ )  {
      uint64_t iVal = 0;
      if ( ! applyOffsetDelta64 ( uint32FromCont ( iIDX ), iDelta, iVal )
           || iVal > std::numeric_limits<uint32_t>::max() ) {
        std::cerr << "Error: stco offset overflow." << std::endl;
        fsOut.setstate(std::ios::failbit);
        return;
      }
      writeUint32 ( fsOut, static_cast<uint32_t>(iVal) );
    }
  }
}

void Box::stco_copy  ( std::fstream &fsIn, std::fstream &fsOut, Box *pBox, int64_t iDelta )
{
  // Copy for stco box.
  index_copy ( fsIn, fsOut, pBox, false, iDelta );
}

void Box::co64_copy  ( std::fstream &fsIn, std::fstream &fsOut, Box *pBox, int64_t iDelta )
{
  // Copy for co64 box.
  index_copy ( fsIn, fsOut, pBox, true, iDelta );
}
