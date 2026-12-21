static uint32_t le32audio(const uint8_t *p){return uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24;}
static uint16_t le16audio(const uint8_t *p){return uint16_t(p[0])|uint16_t(p[1])<<8;}
static bool audioData(const String &path){
  dataStart=0;dataSize=audioFile.size();
  String ext=path;ext.toLowerCase();
  if(ext.endsWith(".mp3")){mp3Mode=mp3Open(audioFile,dataSize);return mp3Mode;}
  if(ext.endsWith(".wav")){
    uint8_t h[16];if(audioFile.read(h,12)!=12||memcmp(h,"RIFF",4)||memcmp(h+8,"WAVE",4))return false;
    bool fmt=false,found=false;uint32_t end=min(uint32_t(audioFile.size()),le32audio(h+4)>UINT32_MAX-8?UINT32_MAX:le32audio(h+4)+8);
    for(uint32_t at=12;at<=end&&end-at>=8;){
      if(!audioFile.seek(at)||audioFile.read(h,8)!=8)return false;
      uint32_t n=le32audio(h+4),body=at+8;
      if(n>end-body)return false;
      if(!memcmp(h,"fmt ",4)){
        if(n<16||audioFile.read(h,16)!=16)return false;
        fmt=le16audio(h)==1&&le16audio(h+2)==2&&le32audio(h+4)==44100&&le16audio(h+12)==4&&le16audio(h+14)==16;
      }else if(!memcmp(h,"data",4)){dataStart=body;dataSize=n;found=true;}
      if(fmt&&found)break;
      if(n==UINT32_MAX||n+(n&1)>end-body)break;
      at=body+n+(n&1);
    }
    if(!fmt||!found)return false;
  }else if(!ext.endsWith(".pcm"))return false;
  return dataSize>=4&&dataSize%4==0&&audioFile.seek(dataStart);
}
