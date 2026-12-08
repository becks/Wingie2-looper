/************************************************************************
 FAUST Architecture File
 Copyright (C) 2019-2020 GRAME, Centre National de Creation Musicale &
 Aalborg University (Copenhagen, Denmark)
 ---------------------------------------------------------------------
 This Architecture section is free software; you can redistribute it
 and/or modify it under the terms of the GNU General Public License
 as published by the Free Software Foundation; either version 3 of
 the License, or (at your option) any later version.
 
 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.
 
 You should have received a copy of the GNU General Public License
 along with this program; If not, see <http://www.gnu.org/licenses/>.
 
 EXCEPTION : As a special exception, you may create a larger work
 that contains this FAUST architecture section and distribute
 that work under terms of your choice, so long as this FAUST
 architecture section is not modified.
 
 ************************************************************************/

#ifndef faust_Wingie2_h_
#define faust_Wingie2_h_

#include <string>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2s.h"
#include "dual_looper.h"
#include "level_meter.h"

class dsp;
class esp32audio;
class MapUI;
#ifdef MIDICTRL
class MidiUI;
class esp32_midi;
#endif
#ifdef SOUNDFILE
class SoundUI;
#endif

class Wingie2
{
    private:
    
        esp32audio* fAudio;
    	dsp* fDSP;
        MapUI* fUI;
    #ifdef MIDICTRL
        esp32_midi* fMIDIHandler;        
        MidiUI* fMIDIInterface;
    #endif
    #ifdef SOUNDFILE
        SoundUI* fSoundUI;
    #endif

    public:
    
        Wingie2(int sample_rate, int buffer_size);
        ~Wingie2();
    
        void setLooperControl(int ch, int cc, int value);
        void setLooperRetention(int ch, float value);
        void setLooperSpeed(int ch, float value);
        void setLooperKeySpeed(int ch, float value);
        void setLooperSpeedMode(int ch, int mode);
        void setLooperLiveInput(bool on);
        void setMonoBass(int hz);
        void setLooperPost(int ch, bool on);
        void setLooperGateMode(int ch, int mode);
        void setLooperRandomMode(int ch, int mode);
        void setLooperRandomMs(int ch, float ms);
        void looperRandomKick(int ch);
        void setLooperRandomDirection(int ch, bool on);
        void setLooperWindow(int ch, int edge, float value);
        void setSideFilter(int ch, int type, float cutoff, float resonance);
        void setSideFilterTarget(int ch, int target);
        void looperGateNote(int ch, uint8_t source, bool on);
        void setResonatorEnv(int ch, int field, float value);
        void resonatorEnvNote(int ch, uint8_t source, bool on);
        void resonatorEnvMeter(int ch, float& inputPeak, bool& inputAbove, bool& gate, float& level);
        bool takeLooperFilled(int ch);
        bool takeLooperWrapped(int ch);
        bool takeLooperProfile(uint32_t out[6]);
        void looperView(int ch, wingie_loop::LoopView& out);
        void looperPeaks(int ch, uint8_t* out, size_t buckets);
        size_t readLevels(uint32_t& from, uint8_t out[][wingie_loop::LevelMeter::kSize], size_t max);
        bool start();
        void stop();
    
        void setParamValue(const std::string&, float);
        float getParamValue(const std::string& path);
};

#endif
