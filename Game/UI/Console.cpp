#include "StdAfx.h"
#include "../Resources/RuntimePaths64.h"
static const char LOCAL_FILE[] = __FILE__;
/////////////////////////////////////////////////////////////////////////////////////
#include <sstream>

#include "Console.h"
#include "../Core/SettingsProfile.h"
#include "../../shared/Common.h"
#include "../Diagnostics/EngineDiagnostics.h"
#include "../Core/StringProcessing.h"
#include "../World/WorldInterface.h"

#include "I3DMain.h"
#include "I3DScreen.h"
#include "I3DEffects.h"
#include "../Core/Time32.h"
#include "../Core/GeneralSettings.h"
#include "../Modding/ModPackage.h"
#include "../Units/MapDataRefresh.h"
#include "../Modding/ModRuntime.h"
#include "../Modding/ModConfiguration.h"
#include <cstdlib>
#include <stdexcept>
#include <vector>
#include <fstream>
#include <iomanip>
#include "I3DCursor.h"
#include "../Modding/ModSettingsPolicy.h"

// CRAP - this include is related to interface and different options on writing statistics
#include "../World/WorldClient.h"
#include "../World/WorldServer.h"
#include "../Players/PlayerServer.h"
#include "../Players/PlayerClient.h"

#include "../AI/AckDatabase.h"

#include "../GameMain.h"
#include "../../external/owned-renderer/Source/embedded_figure_run.h"
// end of CRAP
/////////////////////////////////////////////////////////////////////////////////////
#include <map>
/////////////////////////////////////////////////////////////////////////////////////
using std::map;
/////////////////////////////////////////////////////////////////////////////////////
namespace NConsole {
#ifdef FINALRELEASE
bool bConsoleActive = false;
#else
bool bConsoleActive = true;
#endif // FINALRELEASE
typedef void (*ConsoleCommand)(const CStringArray &szParams);
map<CString, ConsoleCommand> commands;
map<CString, ConsoleCommand> commandsCommon;

void ProcessHelp(const CStringArray &szParams);
void ProcessDrawAll(const CStringArray &szParams);
void ProcessConsole(const CStringArray &szParams);
void ProcessHistory(const CStringArray &szParams);
void ProcessFilter(const CStringArray &szParams);
void ProcessShow(const CStringArray &szParams);
void ProcessListVar(const CStringArray &szParams);
void ProcessLoadVar(const CStringArray &szParams);
void ProcessLastFPS(const CStringArray &szParams);
void ProcessExec(const CStringArray &szParams);
void ProcessDebugInfo(const CStringArray &szParams);
void ProcessGive(const CStringArray &szParams);
void ProcessRefreshMapData(const CStringArray &szParams);
void ProcessFadeout(const CStringArray &szParams);
void ProcessMemUsage(const CStringArray &szParams);
void ProcessLootAll(const CStringArray &szParams);
void ProcessNet(const CStringArray &szParams);
void ProcessGenerateAcks(const CStringArray &szParams);
void ProcessDays(const CStringArray &szParams);
void ProcessFPS(const CStringArray &szParams);

}; // namespace NConsole
/////////////////////////////////////////////////////////////////////////////////////
using namespace NConsole;
/////////////////////////////////////////////////////////////////////////////////////
EFilter NConsole::eCurrentFilter = NONE;
/////////////////////////////////////////////////////////////////////////////////////
class CConsoleBuf : public std::stringbuf
{
    EFilter filter;
    CString szBuf;
    char szLowBuf[1024];

public:
    CConsoleBuf(EFilter _filter)
        : std::stringbuf(szLowBuf, 1024)
        , filter(_filter)
    {
    }
    virtual ~CConsoleBuf() {}
    virtual int sync();
    virtual int overflow(int nCh = EOF);
    virtual int underflow() { return EOF; }
};
/////////////////////////////////////////////////////////////////////////////////////
int CConsoleBuf::overflow(int nCh)
{
    if (filter != NONE && (filter & eCurrentFilter) == 0)
        return 0;
    char *pb = pbase(), *pend = pptr();
    while (pb < pend)
        szBuf += *pb++;
    if (nCh != EOF)
        szBuf += (char)nCh;
    setp(this->pbase(), this->eback());
    return 0;
}
/////////////////////////////////////////////////////////////////////////////////////
int CConsoleBuf::sync()
{
    overflow();
    // Выключенный фильтр не оставляет текста, показывать нечего.
    if (szBuf.IsEmpty())
        return 0;
    theInterface.ConsoleOutput(szBuf);
    szBuf = "";
    return 0;
}

/////////////////////////////////////////////////////////////////////////////////////
// global parameters
static CConsoleBuf aiBuf(AI);
static CConsoleBuf eventBuf(EVENT);
static CConsoleBuf graphicsBuf(GRAPHICS);
static CConsoleBuf rpgBuf(RPG);
static CConsoleBuf unitAcksBuf(UNITACKS);
static CConsoleBuf netBuf(NET);
static CConsoleBuf allBuf(ALL);
static CConsoleBuf gameBuf(NONE);
ostream NConsole::ai(&aiBuf);
ostream NConsole::event(&eventBuf);
ostream NConsole::graphics(&graphicsBuf);
ostream NConsole::rpg(&rpgBuf);
ostream NConsole::net(&netBuf);
ostream NConsole::unitAcks(&unitAcksBuf);
ostream NConsole::all(&allBuf);
ostream NConsole::game(&gameBuf);

/////////////////////////////////////////////////////////////////////////////////////
// command processing
/////////////////////////////////////////////////////////////////////////////////////
static void ProcessScript(const CString &szStart, const CStringArray &szParams, const char *prefix,
                          const char *postfix)
{
    // process script command
    SScriptError error;
    CString szScript(prefix);
    szScript += szStart;
    for (int i = 0; i < szParams.GetSize(); i++)
    {
        szScript += " ";
        szScript += szParams[i];
    }
    szScript += postfix;
    if (!IWorldServer.LoadScriptText(szScript, true, &error))
        game << "Script error: " << error.text << endl;
}
/////////////////////////////////////////////////////////////////////////////////////
const char pszConsoleActivateWord[] = { 0x12, 0x0e, 0x0f, 0x08, 0x01, 0x07,
                                        0x0b, 0x07, 0x04, 0x09, 0x04, 0 };
namespace {
ModSettingsPolicy::Gui gui;
struct Starter {
 std::vector<std::string> registry,file;DWORD objects=100,landscape=100;
 Starter(){
  objects=SettingsProfile::Dword(L"Settings",L"ObjectsDrawRadius",100);
  landscape=SettingsProfile::Dword(L"Settings",L"LandscapeDrawRadius",100);
  for(const auto& line:SettingsProfile::MultiString(L"Settings",L"Console AutoExec")) registry.push_back(SettingsProfile::Ansi(line));
  std::ifstream input("2utoexec.cfg");std::string line;while(std::getline(input,line))file.push_back(line);
 }
};
const Starter& StarterSettings(){static const Starter settings;return settings;}
std::string ObjectText(CMapObject* object){return object?ModSettingsPolicy::Object(object->GetGameClassName(),object->GetID()):"null";}
void SetAddonDebug(const CStringArray& args){
 CString type; if(args.GetSize()>=2)type=args[1];
 const int level=args.GetSize()>=3?atoi((LPCSTR)args[2]):-1;
 if(type==""||type=="help"){
  game<<"Usage:\n\taddon debug {type} [level]\n\n"
        "Set debug level for type of addon's debugging settings\n"
        "or show current value if level is not specified\n\n"
        "Types:\n"
        "* log      - addon log file (current: "<<EngineDiagnostics::GetLogLevel(false)<<")\n"
        "* console  - addon's messages to console (current: "<<EngineDiagnostics::GetLogLevel(true)<<")\n"
        "\nLevels:\n"
        "* 4        - disable\n"
        "* 3        - error\n"
        "* 2        - warning\n"
        "* 1        - information\n"
        "* 0        - debug"<<endl;
 }else if(type=="console"){
  if(level>=0)EngineDiagnostics::SetLogLevel(true,level);
  else game<<"Current console log level: "<<EngineDiagnostics::GetLogLevel(true)<<endl;
 }else if(type=="log"){
  if(level>=0)EngineDiagnostics::SetLogLevel(false,level);
  else game<<"Current addon log level: "<<EngineDiagnostics::GetLogLevel(false)<<endl;
 }else game<<"Unknown debug type: "<<(LPCSTR)type<<endl;
}
void ProcessAddon(const CStringArray& args){
 auto* mod=ModRuntime::Resources();
 if(args.GetSize()&&args[0]=="info"){game<<"Integrated EIRebuild addon source 39454a3; mod: "<<(mod?mod->Directory():"none")<<endl;return;}
 if(args.GetSize()&&args[0]=="debug"){SetAddonDebug(args);return;}
 if(args.GetSize()&&args[0]!="help"){game<<"Unknown command: "<<(LPCSTR)args[0]<<endl;return;}
 game<<"addon info - integrated addon source and active mod\naddon debug [args]  - set addon's debug settings"<<endl;
}
void ProcessExecs(const CStringArray& args){
 if(args.GetSize()!=1){game<<"execs [script file]"<<endl;return;}
 if(!theWorldServer.script.Load(args[0])){auto error=theWorldServer.script.GetLastError();game<<"Script error: line "<<error.nLine<<", "<<error.text<<endl;}
}
void ProcessListGVar(const CStringArray&){
 auto& vars=theWorldServer.script.GetGlobalVars();
 auto list=[&](auto& set,const char* type,auto render){
  for(int i=0;i<set.GetSize();++i){const char* name=nullptr;if(!set.TryGetVarName(i,name))continue;
   game<<ModSettingsPolicy::Variable(name,type,render(set[i]))<<endl;}};
 list(vars.fVars,"float",[](float value){std::ostringstream out;out<<std::fixed<<std::setprecision(6)<<value;return out.str();});
 list(vars.szVars,"string",[](const CString& value){return "\""+std::string((LPCSTR)value)+"\"";});
 list(vars.oVars,"object",[](CScriptObject& value){return ObjectText(value.GetObject());});
 list(vars.gVars,"group",[](CScriptObjectGroup& value){std::string out;for(int i=0;i<value.GetSize();++i){if(i)out+=", ";out+=ObjectText(value.GetAt(i).GetObject());}return out.empty()?std::string("empty"):out;});
}
void ProcessNoGui(const CStringArray& args){
 std::vector<std::string> input;for(int i=0;i<args.GetSize();++i)input.emplace_back((LPCSTR)args[i]);
 if(!gui.Set(input)){game<<"nogui 0 - show all\nnogui 1 - hide GUI, show cursor\nnogui 2 - hide GUI and cursor"<<endl;return;}
 theCursor.Show(gui.cursor);game<<"GUI: "<<(gui.controls?"show":"hide")<<", cursor: "<<(gui.cursor?"show":"hide")<<endl;
}
void ProcessHudBatch(const CStringArray& args){
 if(args.GetSize()==1&&(args[0]=="0"||args[0]=="1"))owned::batch_interface_figures=args[0]=="1";
 else game<<"hudbatch 0 - draw HUD figures one by one, as before\nhudbatch 1 - draw HUD figures in one batch"<<endl;
 game<<"HUD batching: "<<(owned::batch_interface_figures?"on":"off")<<endl;
}
}
bool NConsole::ApplyNoGui(bool& show){return gui.Apply(show);}
float NConsole::ObjectsDrawRadius(){return ModRuntime::Resources()?float(StarterSettings().objects):100.f;}
float NConsole::LandscapeDrawRadius(){return ModRuntime::Resources()?float(StarterSettings().landscape):100.f;}
void NConsole::RunAutoExec(const char* original){
 if(!ModRuntime::Resources()){Process(original);return;}
 const auto& settings=StarterSettings();ModSettingsPolicy::AutoExec(settings.registry,settings.file,original,[](const char* command){Process(command);});
}

void NConsole::Process(const char *pszCommand)
{
    // initialize commands map
    commands["help"] = ProcessHelp;
    size_t addedCount=0;const auto* added=ModSettingsPolicy::Commands(addedCount);
    for(size_t i=0;i<addedCount;++i){ConsoleCommand handler=nullptr;
        switch(added[i].command){
        case ModSettingsPolicy::Command::Addon:handler=ProcessAddon;break;
        case ModSettingsPolicy::Command::Execs:handler=ProcessExecs;break;
        case ModSettingsPolicy::Command::ListGvar:handler=ProcessListGVar;break;
        case ModSettingsPolicy::Command::NoGui:handler=ProcessNoGui;break;}
        (added[i].admin?commands:commandsCommon)[added[i].name]=handler;
    }
    commands["drawall"] = ProcessDrawAll;
    commands["debuginfo"] = ProcessDebugInfo;
    commandsCommon["console"] = ProcessConsole;
    commands["history"] = ProcessHistory;
    commands["filter"] = ProcessFilter;
    commands["show"] = ProcessShow;
    commands["listvar"] = ProcessListVar;
    commands["loadvar"] = ProcessLoadVar;
    commandsCommon["lastfps"] = ProcessLastFPS;
    commandsCommon["exec"] = ProcessExec;
    commandsCommon["execute"] = ProcessExec;
    commands["give"] = ProcessGive;
    commandsCommon["refresh_map_data"] = ProcessRefreshMapData;
    commands["fadeout"] = ProcessFadeout;
    commands["memusage"] = ProcessMemUsage;
    commands["lootall"] = ProcessLootAll;
    commands["net"] = ProcessNet;
    commands["generateacks"] = ProcessGenerateAcks;
    commands["days"] = ProcessDays;
    commandsCommon["fps"] = ProcessFPS;
    commandsCommon["hudbatch"] = ProcessHudBatch;

    // parse input string
    CString szCmd;
    CStringArray szParams;

    NStrProc::SplitStringQuotes(pszCommand, szParams);

    if (!szParams.GetSize()) // empty
        return;

    szCmd = szParams[0];
    szParams.RemoveAt(0);

    // processing
    if (szCmd[0] == '@') // script commands
    {
        if (bConsoleActive)
            ProcessScript(szCmd.Mid(1), szParams, "WorldScript(", ")");
        return;
    }
    else if (szCmd[0] == '#') // script function returning float
    {
        if (bConsoleActive)
            ProcessScript(szCmd.Mid(1), szParams, "WorldScript( ConsoleFloat( ", " ))");
        return;
    }
    else if (szCmd[0] == '$') // script function returning string
    {
        if (bConsoleActive)
            ProcessScript(szCmd.Mid(1), szParams, "WorldScript( ConsoleString( ", " ))");
        return;
    }
    else
    {
        szCmd.MakeLower();
        for (int i = 0; i < szParams.GetSize(); i++)
            szParams[i].MakeLower();
        if (szCmd == "quit" || szCmd == "exit") // exit/quit console command
        {
            NGame::QuitProgram(0);
        }
        else if (commandsCommon[szCmd]) // another console commands
            commandsCommon[szCmd](szParams);
        else if (!bConsoleActive)
        {
            char *pszCmd = szCmd.GetBuffer(12);
            while (*pszCmd)
                (*pszCmd++) ^= 0x66;
            szCmd.ReleaseBuffer();
            if (strcmp(szCmd, pszConsoleActivateWord) == 0)
            {
                bConsoleActive = true;
                game << "Activated!" << endl;
            }
            else
                game << "Unknown command" << endl;
        }
        else if (bConsoleActive && commands[szCmd]) // another console commands
        {

            commands[szCmd](szParams);
        }
        else // unknown command
            game << "Unknown command" << endl;
    }
}
/////////////////////////////////////////////////////////////////////////////////////
template<class Output>
static void ApplyDrawAll(const CStringArray &args, bool restricted, int &visibleOnly, Output output)
{
    if (args.GetSize() == 0)
        return;
    if (restricted)
        output("Stop right now you criminal scum!");
    else
        visibleOnly = atoi(args[0].GetString()) ? 0 : 1;
}

void NConsole::ProcessDrawAll(const CStringArray &szParams)
{
    if (szParams.GetSize() == 0)
        return;
    CModPackage *package = ModRuntime::Current();
    const bool restricted = package && package->CombatSetting("JMVNoDrawall") != 0;
    ApplyDrawAll(szParams, restricted, theSettings.nDrawVisibleOnly,
                 [](const char *line) { game << line << endl; });
}

std::string NConsole::CheckDrawAllCommand()
{
    using Json = nlohmann::json;
    auto require = [](bool value, const char *message) {
        if (!value) throw std::runtime_error(message);
    };
    size_t count = 0;
    const auto *rules = ModConfiguration::CombatRules(count);
    bool found = false;
    for (size_t i = 0; i < count; ++i)
        if (strcmp(rules[i].key, "JMVNoDrawall") == 0) {
            require(!rules[i].fallback, "NoDrawall must default false");
            found = true;
        }
    require(found, "NoDrawall configuration rule missing");
    Json cases = Json::array();
    auto run = [&](const char *command, bool restricted, int &visibility, std::vector<std::string> &lines) {
        CStringArray args;
        NStrProc::SplitStringQuotes(command, args);
        require(args.GetSize() && args[0] == "drawall", "Local parser command mismatch");
        args.RemoveAt(0);
        for (int i = 0; i < args.GetSize(); ++i) args[i].MakeLower();
        ApplyDrawAll(args, restricted, visibility, [&](const char *line) { lines.emplace_back(line); });
    };
    {
        int visibility = 7; std::vector<std::string> lines;
        run("drawall -2tail 0", false, visibility, lines);
        require(visibility == 0 && lines.empty(), "First nonzero atoi argument differs");
        cases.push_back({{"id", "allowed-first-nonzero"}, {"visibility", visibility}, {"lines", lines}});
    }
    {
        int visibility = 0; std::vector<std::string> lines;
        run("drawall 0", false, visibility, lines);
        require(visibility == 1, "Zero argument differs");
        run("drawall help", false, visibility, lines);
        run("drawall", false, visibility, lines);
        require(visibility == 1 && lines.empty(), "Text atoi or empty argument differs");
        cases.push_back({{"id", "zero-text-and-no-argument"}, {"visibility", visibility}, {"lines", lines}});
    }
    {
        int visibility = 7; std::vector<std::string> lines;
        run("drawall 0", true, visibility, lines);
        run("drawall", true, visibility, lines);
        require(visibility == 7 && lines.size() == 1 && lines[0] == "Stop right now you criminal scum!",
                "Restriction output or empty-argument order differs");
        cases.push_back({{"id", "restricted-and-empty"}, {"visibility", visibility}, {"lines", lines}});
    }
    return Json({{"success", true}, {"cases", cases}, {"productionHelper", true}, {"realCStringParser", true},
                 {"defaultFalseRule", true}, {"globalSettingsWritten", false}, {"consoleProcessRun", false},
                 {"hostCreated", false}, {"worldCreated", false}, {"screenCreated", false}, {"deviceCreated", false},
                 {"audioStarted", false}, {"saveRead", false}}).dump();
}

void NConsole::ProcessDebugInfo(const CStringArray &szParams)
{
    if (!szParams.GetSize())
    {
        game << "Invalid debug info position" << endl;
        return;
    }
    CRect rect(10, 10, 290, 290);
    if (szParams[0] == "left" || szParams[0] == "l")
        rect = CRect(10, 10, 290, 590);
    else if (szParams[0] == "right" || szParams[0] == "r")
        rect = CRect(510, 10, 790, 590);
    else if (szParams[0] == "lefttop" || szParams[0] == "lt")
        rect = CRect(10, 10, 290, 290);
    else if (szParams[0] == "righttop" || szParams[0] == "rt")
        rect = CRect(510, 10, 790, 290);
    else
    {
        game << "Invalid debug info position" << endl;
        return;
    }
    theInterface.DebugInfoResize(rect);
}
/////////////////////////////////////////////////////////////////////////////////////
void NConsole::ProcessConsole(const CStringArray &szParams)
{
    if (!szParams.GetSize())
    {
        game << "Invalid console position" << endl;
        return;
    }
    CRect rect(0, 0, 800, 150);
    if (szParams[0] == "left" || szParams[0] == "l")
        rect = CRect(0, 0, 200, 600);
    else if (szParams[0] == "right" || szParams[0] == "r")
        rect = CRect(600, 0, 800, 600);
    else if (szParams[0] == "top" || szParams[0] == "t")
        rect = CRect(0, 0, 800, 150);
    else if (szParams[0] == "bottom" || szParams[0] == "b")
        rect = CRect(0, 450, 800, 600);
    else if (szParams[0] == "center" || szParams[0] == "c")
        rect = CRect(200, 150, 600, 450);
    else if (szParams[0] == "fullscreen" || szParams[0] == "f")
        rect = CRect(0, 0, 800, 600);
    else
    {
        game << "Invalid console position" << endl;
        return;
    }
    theInterface.ConsoleResize(rect);
}
/////////////////////////////////////////////////////////////////////////////////////
void NConsole::ProcessHistory(const CStringArray &szParams)
{
    if (!szParams.GetSize())
    {
        game << "Invalid parameters" << endl;
        return;
    }
    int num = atoi(szParams[0]);
    theInterface.ConsoleHistory(num);
}
/////////////////////////////////////////////////////////////////////////////////////
void NConsole::ProcessFilter(const CStringArray &szParams)
{
    // set filter mode
    EFilter eSetFilter = NONE;
    if (!szParams.GetSize())
    {
        game << "AI: " << (eCurrentFilter & AI ? "on" : "off");
        game << "\nEVENT: " << (eCurrentFilter & EVENT ? "on" : "off");
        game << "\nGRAPHICS: " << (eCurrentFilter & GRAPHICS ? "on" : "off");
        game << "\nRPG: " << (eCurrentFilter & RPG ? "on" : "off");
        game << "\nUNITACKS: " << (eCurrentFilter & UNITACKS ? "on" : "off");
        game << "\nNET: " << (eCurrentFilter & NET ? "on" : "off");
        game << endl;
        return;
    }

    if (szParams[0] == "none")
        eSetFilter = NONE;
    else if (szParams[0] == "ai")
        eSetFilter = AI;
    else if (szParams[0] == "event")
        eSetFilter = EVENT;
    else if (szParams[0] == "graphics")
        eSetFilter = GRAPHICS;
    else if (szParams[0] == "rpg")
        eSetFilter = RPG;
    else if (szParams[0] == "unitacks")
        eSetFilter = UNITACKS;
    else if (szParams[0] == "net")
        eSetFilter = NET;
    else if (szParams[0] == "all")
        eSetFilter = ALL;
    else
    {
        game << "Invalid parameters" << endl;
        return;
    }

    if (szParams.GetSize() > 1)
    {
        if (szParams[1] == "1" || szParams[1] == "on")
            eCurrentFilter = static_cast<EFilter>(eCurrentFilter | eSetFilter);
        else if (szParams[1] == "0" || szParams[1] == "off")
            eCurrentFilter = static_cast<EFilter>(eCurrentFilter & ~eSetFilter);
        else
            game << "Invalid parameters" << endl;
    }
    else
        eCurrentFilter = eSetFilter;
}
/////////////////////////////////////////////////////////////////////////////////////
void NConsole::ProcessShow(const CStringArray &szParams)
{
    if (szParams.GetSize() < 2)
    {
        game << "Invalid number of parameters for command \"show\"" << endl;
        return;
    }
    // fps
    if (szParams[0] == "fps")
    {
        if (szParams[1] == "1" || szParams[1] == "on")
            theWorld.ShowFPSOn();
        else if (szParams[1] == "0" || szParams[1] == "off")
            theWorld.ShowFPSOff();
    }
    else if (szParams[0] == "managers")
    {
        if (szParams[1] == "1" || szParams[1] == "on")
            theWorld.ShowManagersOn();
        else if (szParams[1] == "0" || szParams[1] == "off")
            theWorld.ShowManagersOff();
    }
    else if (szParams[0] == "render_info")
    {
        if (szParams[1] == "1" || szParams[1] == "on")
            theWorld.ShowRenderInfoOn();
        else if (szParams[1] == "0" || szParams[1] == "off")
            theWorld.ShowRenderInfoOff();
    }
    else if (szParams[0] == "world_data")
    {
        if (szParams[1] == "1" || szParams[1] == "on")
            theWorld.ShowWorldDataOn();
        else if (szParams[1] == "0" || szParams[1] == "off")
            theWorld.ShowWorldDataOff();
    }
    else
        game << "Invalid parameters in command 'show'" << endl;
}
/////////////////////////////////////////////////////////////////////////////////////
void NConsole::ProcessListVar(const CStringArray &szParams)
{
    if (szParams.GetSize() == 0)
    {
        game << "usage: listvar [Nplayer] <[output file name]>" << endl;
        return;
    }
    CPlayer *pPlayer;
    pPlayer = theWorldServer.GetPlayer(atoi(szParams[0]));
    if (!pPlayer)
    {
        game << "Wrong player number" << endl;
        return;
    }

    BOOL bOutputFile = FALSE;
    CString szStr;
    CStdioFile file;
    if (szParams.GetSize() > 1)
    {
        bOutputFile = file.Open(RuntimePaths64::Log(std::filesystem::path((LPCSTR)szParams[1]).filename().string().c_str()).string().c_str(), CFile::modeWrite | CFile::modeCreate);
        if (!bOutputFile)
            game << "Cannot open file " << szParams[1] << " for writing" << endl;
    }

    for (auto it = pPlayer->party.vars.begin(); it != pPlayer->party.vars.end(); ++it)
    {
        game << it->first << " = " << it->second << endl;
        if (bOutputFile)
        {
            szStr.Format("%s %g\n", it->first.c_str(), it->second);
            file.WriteString(szStr);
        }
    }

    if (bOutputFile)
        file.Close();
}
/////////////////////////////////////////////////////////////////////////////////////
void NConsole::ProcessLoadVar(const CStringArray &szParams)
{
    if (szParams.GetSize() < 2)
    {
        game << "usage: loadvar [N player] [input file name]" << endl;
        return;
    }
    CPlayer *pPlayer = theWorldServer.GetPlayer(atoi(szParams[0]));
    if (!pPlayer)
    {
        game << "Wrong player number" << endl;
        return;
    }
    CPlayerServer *pPlayerServer = static_cast<CPlayerServer *>(pPlayer->GetPlayerSpecific());
    if (!pPlayerServer)
    {
        game << "Wrong player number" << endl;
        return;
    }

    CString szStr;
    CStringArray szStrArray;
    CStdioFile file;
    const auto captured = RuntimePaths64::Log(std::filesystem::path((LPCSTR)szParams[1]).filename().string().c_str());
    const CString input = std::filesystem::is_regular_file(captured) ? CString(captured.string().c_str()) : szParams[1];
    if (!file.Open(input, CFile::modeRead))
    {
        game << "Cannot open file " << szParams[1] << " for reading" << endl;
        return;
    }

    while (file.ReadString(szStr))
    {
        NStrProc::SplitString(szStr, szStrArray, ' ');
        if (szStrArray.GetSize() > 1)
            pPlayerServer->SetVar(szStrArray[0], static_cast<float>(atof(szStrArray[1])));
    }

    file.Close();
}
/////////////////////////////////////////////////////////////////////////////////////
void NConsole::ProcessLastFPS(const CStringArray &szParams)
{
    game << "Current FPS: " << 1000.0f / static_cast<float>(GetRenderer()->GetLastFrameTime())
         << endl;
}
/////////////////////////////////////////////////////////////////////////////////////
void NConsole::ProcessExec(const CStringArray &szParams)
{
    CString szCommand, szFileName;
    if (szParams.GetSize() == 0)
    {
        game << "usage: exec<ute> [input file name]" << endl;
        return;
    }
    szFileName = szParams[0];
    szFileName.TrimLeft('\"');
    szFileName.TrimRight('\"');
    CStdioFile file;
    if (file.Open(szFileName, CFile::modeRead | CFile::typeText) == FALSE)
    {
        game << "Cannot open file " << szParams[0] << " for reading" << endl;
        return;
    }
    while (file.ReadString(szCommand))
        Process(szCommand);
    file.Close();
}
/////////////////////////////////////////////////////////////////////////////////////
void NConsole::ProcessGive(const CStringArray &szParams)
{
    // Номер игрока можно не писать: give exp 1000
    const bool bNumber = szParams.GetSize() > 0 && isdigit(static_cast<unsigned char>(szParams[0][0]));
    const int nWhat = bNumber ? 1 : 0;
    const CString szWhat = szParams.GetSize() > nWhat ? szParams[nWhat] : CString();
    const CString szValue = szParams.GetSize() > nWhat + 1 ? szParams[nWhat + 1] : CString();
    if (szWhat.IsEmpty())
    {
        game << "give [NPlayer] money [NMoney]" << endl;
        game << "give [NPlayer] exp [NExp]" << endl;
        game << "NPlayer may be omitted. Not in the camp." << endl;
        return;
    }
    CPlayer *pPlayer = theWorldServer.GetPlayer(bNumber ? atoi(szParams[0]) : 0);
    CPlayerServer *pPlayerServer = pPlayer ? static_cast<CPlayerServer *>(pPlayer->GetPlayerSpecific()) : nullptr;
    if (!pPlayerServer)
    {
        game << "Wrong player number" << endl;
        return;
    }
    if (szWhat == "assortment")
    {
        theInterface.GetCurrentScreen()->GenerateCheatAssortment();
        return;
    }
    if ((szWhat != "money" && szWhat != "exp") || szValue.IsEmpty())
    {
        game << "Give what?" << endl;
        return;
    }
    // Открытое окно лагеря держит свою копию отряда: подмена под ним потеряла бы неподтверждённые покупки.
    if (pPlayer->curInterface == IFACE_CAMP)
    {
        game << "Leave the camp first, then repeat the command" << endl;
        return;
    }
    // На локации числа героев живут у юнитов: опыт, записанный только в отряд, пропал бы при выходе.
    const bool bOnMap = theWorldServer.curInterface == IFACE_MISSION || theWorldServer.curInterface == IFACE_BASE;
    if (szWhat == "money")
    {
        pPlayer->party.nMoney += atoi(szValue);
        if (bOnMap)
        {
            CList<CItem *, CItem *> items;
            pPlayer->AddItemsToHoover(items); // как награда из задания, рассылает деньги
        }
        else
            pPlayerServer->SendParty();
    }
    else if (bOnMap)
        theWorldServer.GainExperience(pPlayer, float(atof(szValue)));
    else
    {
        int nUnits = static_cast<int>(pPlayer->party.people.GetSize());
        float fExp = float(atof(szValue) / Max(nUnits, 1));
        for (int i = 0; i < nUnits; i++)
            pPlayer->party.people[i].stats.GainExperience(fExp);
        if (nUnits > 0)
            theWorldServer.CreditBaseCompanions(*pPlayer, fExp);
        pPlayerServer->SendParty();
    }
    game << "Done: " << static_cast<LPCSTR>(szWhat) << " " << static_cast<LPCSTR>(szValue) << endl;
}
/////////////////////////////////////////////////////////////////////////////////////
void NConsole::ProcessRefreshMapData(const CStringArray &)
{
    CModPackage *package = ModRuntime::Current();
    const MapDataRefresh::Result result = package ? package->RefreshMapData() : MapDataRefresh::Result();
    if (!result.ready)
    {
        game << "Enter a location first, then repeat the command" << endl;
        return;
    }
    game << "Enemies on this map: updated " << result.updated << " (new gear or spells: " << result.equipment << "), already up to date "
         << result.same << ", not updated " << result.failed << " (see the journal)" << endl;
    game << "Not touched: dead " << result.dead << ", party and tamed " << result.party << ", your items" << endl;
    game << "This save is now marked as refreshed. Repeat on other visited maps" << endl;
}
/////////////////////////////////////////////////////////////////////////////////////
extern void TypeMemoryUsage();
void NConsole::ProcessMemUsage(const CStringArray &szParams)
{
    TypeMemoryUsage();
}
/////////////////////////////////////////////////////////////////////////////////////
void NConsole::ProcessLootAll(const CStringArray &szParams)
{
    game << "Looting..." << endl;
    theWorldServer.LootAllCorpses();
}
/////////////////////////////////////////////////////////////////////////////////////
void NConsole::ProcessHelp(const CStringArray &szParams)
{
    game << "Commands are:" << endl;
    game << "ADDON [info|debug], EXECS [script file], LISTGVAR, NOGUI [0|1|2], HUDBATCH [0|1]" << endl;

    game << "HELP" << endl;
    game << "  show this screen" << endl;
    game << "DEBUGINFO [pos]" << endl;
    game << "  change debug info position; <pos> = l<eft>, r<ight>, rt, righttop, lt, lefttop"
         << endl;
    game << "CONSOLE [pos]" << endl;
    game << "  change console position; <pos> = l<eft>, r<ight>, t<op>, b<ottom>, c<enter>, "
            "f<ullscreen>"
         << endl;
    game << "HISTORY [N lines]" << endl;
    game << "  change console history depth" << endl;
    game << "FILTER <[type] [1|on|0|off]]>" << endl;
    game << "  filter system messages; [type] = none, ai, event, graphics, rpg, net, unitacks, all"
         << endl;
    //	game << "SHOW" << endl;
    //	"fps managers render_info world_data"
    game << "LISTVAR [N player] <[output file name]>" << endl;
    game << "  dump list of global script variables to console and to file if needed" << endl;
    game << "LOADVAR [N player] [input file name]" << endl;
    game << "  load previously dumped list of global script variables from file" << endl;
    game << "LASTFPS" << endl;
    game << "  show last fps" << endl;
    game << "EXEC<UTE> [input file name]" << endl;
    game << "  execute text file with console commands" << endl;
    game << "QUIT, EXIT" << endl;
    game << "  exit game" << endl;
}
/////////////////////////////////////////////////////////////////////////////////////
void NConsole::ProcessFadeout(const CStringArray &szParams)
{
    if (szParams.GetSize() > 0)
    {
        theInterface.GetIEffect()->Fadeout(atoi(szParams[0]));
        game << "Ok" << endl;
    }
    else
        game << "FADEOUT nMillSec" << endl;
}
/////////////////////////////////////////////////////////////////////////////////////
extern int nShowClientTimeBalance;
void NConsole::ProcessNet(const CStringArray &szParams)
{
    if (szParams.GetSize() != 2)
    {
        game << "net client 0/1 - show client traffic" << endl;
        game << "net server 0/1 - show server traffic" << endl;
        game << "net time 0/1   - show client time counting info" << endl;
        return;
    }
    if (szParams[0].CompareNoCase("client") == 0)
        theWorld.GetPlayer()->GetPlayer()->bShowTraffic = atoi(szParams[1]);
    if (szParams[0].CompareNoCase("server") == 0)
    {
        CPlayer *pPlayer = theWorldServer.GetPlayer(0);
        if (pPlayer)
            pPlayer->bShowTraffic = atoi(szParams[1]);
    }
    if (szParams[0].CompareNoCase("time") == 0)
        nShowClientTimeBalance = atoi(szParams[1]);
    if (szParams[0].CompareNoCase("zone") == 0)
    {

    }
}
/////////////////////////////////////////////////////////////////////////////////////
void ProcOut(CStdioFile &file, const SAckEntryVector *pVector)
{
    if (!pVector)
        return;
    CString szTmp;
    for (auto it = pVector->begin(); it != pVector->end(); ++it)
        if (!it->szDescription.empty())
        {
            szTmp.Format("#say %s\n", it->szKey.c_str());
            file.WriteString(szTmp);
            szTmp.Format("%s\n", it->szDescription.c_str());
            file.WriteString(szTmp);
        }
}
void ProcOut2(CStdioFile &file, const SAckEntryBoredVector *pVector)
{
    if (!pVector)
        return;
    CString szTmp;
    for (auto it = pVector->begin(); it != pVector->end(); ++it)
        if (!it->szDescription.empty())
        {
            szTmp.Format("#say %s\n", it->szKey.c_str());
            file.WriteString(szTmp);
            szTmp.Format("%s\n", it->szDescription.c_str());
            file.WriteString(szTmp);
        }
}
void NConsole::ProcessGenerateAcks(const CStringArray &szParams)
{
    CStdioFile file;
    if (file.Open(RuntimePaths64::Log("scenack.txt").string().c_str(), CFile::modeCreate | CFile::modeWrite) ==
        FALSE)
        return;
    int i;
    std::unordered_map<DWORD, SAckEntryVector *>::const_iterator it;
    for (i = 0; i < theAckDatabase.ackHeroAcks.GetNumEntries(); i++)
    {
        const SAckHeroAck *pAck = theAckDatabase.ackHeroAcks[i];
        for (it = pAck->acks.begin(); it != pAck->acks.end(); ++it)
            ProcOut(file, it->second);
        ProcOut2(file, &pAck->ackBored);
    }
    for (i = 0; i < theAckDatabase.ackUnitAcks.GetNumEntries(); i++)
    {
        const SAckUnitGeneral *pAck = theAckDatabase.ackUnitAcks[i];
        for (it = pAck->acks.begin(); it != pAck->acks.end(); ++it)
            ProcOut(file, it->second);
    }
    for (i = 0; i < theAckDatabase.ackNPCAcks.GetNumEntries(); i++)
    {
        const SAckNPC *pAck = theAckDatabase.ackNPCAcks[i];
        for (it = pAck->acks.begin(); it != pAck->acks.end(); ++it)
            ProcOut(file, it->second);
    }
    file.Close();
}
/////////////////////////////////////////////////////////////////////////////////////
void NConsole::ProcessDays(const CStringArray &szParams)
{
    int i, nYear, nMonth, nDay;
    __time32_t time1, time2;

    if (szParams.GetSize() < 2)
        goto wrongpar;
    if (szParams[0].GetLength() < 8 || szParams[1].GetLength() < 8)
        goto wrongpar;
    for (i = 0; i < 8; i++)
    {
        char c = szParams[0][i];
        if (c < '0' || c > '9')
            goto wrongpar;
    }
    for (i = 0; i < 8; i++)
    {
        char c = szParams[1][i];
        if (c < '0' || c > '9')
            goto wrongpar;
    }
    nYear = atoi(szParams[0].Mid(4, 4));
    if (nYear < 1900)
        goto wrongpar;
    nMonth = atoi(szParams[0].Mid(2, 2));
    if (nMonth < 1 || nMonth > 12)
        goto wrongpar;
    nDay = atoi(szParams[0].Mid(0, 2));
    if (nDay < 1 || nDay > 31)
        goto wrongpar;
    time1 = CTime32::Make(nYear, nMonth, nDay, 6, 0, 0);

    nYear = atoi(szParams[1].Mid(4, 4));
    if (nYear < 1900)
        goto wrongpar;
    nMonth = atoi(szParams[1].Mid(2, 2));
    if (nMonth < 1 || nMonth > 12)
        goto wrongpar;
    nDay = atoi(szParams[1].Mid(0, 2));
    if (nDay < 1 || nDay > 31)
        goto wrongpar;
    time2 = CTime32::Make(nYear, nMonth, nDay, 7, 1, 1);

    game << "Your age: " << (time2 - time1) / (24 * 3600) << " days" << endl;
    return;

wrongpar:
    game << "usage: days [ddmmyyyy] [DDMMYYYY]" << endl;
    game << "ddmmyyyy - date of birth" << endl;
    game << "DDMMYYYY - current date" << endl;
    game << "example:" << endl;
    game << "> days 25011978 01072000" << endl;
    game << "Your age: 8192 days" << endl;
}
/////////////////////////////////////////////////////////////////////////////////////
void NConsole::ProcessFPS(const CStringArray &szParams)
{
    if (szParams.GetSize() < 1)
    {
        game << "Invalid number of parameters for command \"FPS\"" << endl;
        return;
    }
    if (szParams[0] == "1" || szParams[0] == "on")
        theInterface.ShowFPS(true);
    else if (szParams[0] == "0" || szParams[0] == "off")
        theInterface.ShowFPS(false);
}
/////////////////////////////////////////////////////////////////////////////////////
