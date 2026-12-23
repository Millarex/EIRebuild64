#include "StdAfx.h"
#include "ModAudioConfig.h"
#include "../Resources/FileRegistry.h"
#include "../Modding/ModConfiguration.h"
ModAudioConfig& ModAudioSettings(){static ModAudioConfig cfg;return cfg;}
void ConfigureModAudio(CFileRegistry& reg,const std::string& root){auto& c=ModAudioSettings();c=ModAudioConfig{};
c.JMVSpeechMusicDucking=ModConfiguration::Bool(reg,"Addon","JMVSpeechMusicDucking",false);
c.JMVFixStepSoundVariantGenerator=ModConfiguration::Bool(reg,"Addon","JMVFixStepSoundVariantGenerator",false);
c.JMVSuppressEmptyStartSfx=ModConfiguration::Bool(reg,"Addon","JMVSuppressEmptyStartSfx",false);c.addonPath=root+"\\";
c.JMVSfxReverbOutdoorLevel=ModConfiguration::Float(reg,"Addon","JMVSfxReverbOutdoorLevel",.06f);
c.JMVSfxReverbOutdoorReflection=ModConfiguration::Float(reg,"Addon","JMVSfxReverbOutdoorReflection",.08f);
c.JMVSfxReverbOutdoorDecay=ModConfiguration::Float(reg,"Addon","JMVSfxReverbOutdoorDecay",.55f);
c.JMVSfxReverbCaveLevel=ModConfiguration::Float(reg,"Addon","JMVSfxReverbCaveLevel",.22f);
c.JMVSfxReverbCaveReflection=ModConfiguration::Float(reg,"Addon","JMVSfxReverbCaveReflection",.12f);
c.JMVSfxReverbCaveDecay=ModConfiguration::Float(reg,"Addon","JMVSfxReverbCaveDecay",1.8f);
c.JMVMiniaudioMissingAudioCatalogDiagnostic=ModConfiguration::Bool(reg,"Addon","JMVMiniaudioMissingAudioCatalogDiagnostic",false);
}
