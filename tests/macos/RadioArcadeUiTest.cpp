// Real bundled-plugin process: default On, native tab, persistent Off, and installed override.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <wx/app.h>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/fileconf.h>
#include <wx/listctrl.h>
#include <wx/menu.h>
#include <wx/socket.h>
#include <wx/utils.h>
#ifdef RAGTIME_EMBED_DATA2G
#include "EmbeddedModem.h"
#endif
#include "MainFrame.h"
#include "PluginsDialog.h"
#include "Prefs.h"
#include "TabBook.h"
class TestApp : public wxApp {};
template<class T> T* find(wxWindow* parent) {
 for(auto* w:parent->GetChildren()){if(auto* p=dynamic_cast<T*>(w))return p;if(auto* p=find<T>(w))return p;}return nullptr;
}
void settle(){wxTheApp->ProcessPendingEvents();wxYield();wxMilliSleep(20);}
bool arcadeTab(MainFrame* frame){auto* book=find<TabBook>(frame);for(size_t i=0;book&&i<book->GetPageCount();++i)if(book->GetPageText(i).Contains("Arcade"))return true;return false;}
bool inspect(MainFrame* frame,const char* name,const char* state,bool disable=false){
 bool matched=false;
 wxTheApp->CallAfter([&]{for(auto* w:wxTopLevelWindows)if(auto* dialog=dynamic_cast<PluginsDialog*>(w)){
  auto* list=find<wxListCtrl>(dialog);
  for(long i=0;list&&i<list->GetItemCount();++i){
   if(list->GetItemText(i,0)!=name)continue;
   list->SetItemState(i,wxLIST_STATE_SELECTED,wxLIST_STATE_SELECTED);
   wxListEvent selected(wxEVT_LIST_ITEM_SELECTED,list->GetId());selected.SetIndex(i);list->ProcessWindowEvent(selected);
   matched=list->GetItemText(i,3)==state&&list->GetItemText(i,4).empty()&&list->GetItemCount()==3;
   if(disable){for(auto* child:dialog->GetChildren())if(auto* checkbox=dynamic_cast<wxCheckBox*>(child);checkbox&&checkbox->GetLabel()=="On"){
    matched=matched&&checkbox->GetValue();checkbox->SetValue(false);wxCommandEvent off(wxEVT_CHECKBOX,checkbox->GetId());off.SetInt(0);checkbox->ProcessWindowEvent(off);
   }}
   break;
  }
  dialog->EndModal(wxID_CLOSE);break;
 }});
 wxCommandEvent menu(wxEVT_MENU,frame->GetMenuBar()->FindMenuItem("Settings","Plugins..."));frame->ProcessWindowEvent(menu);return matched;
}
void close(MainFrame* frame){frame->Close(true);for(int n=0;n<30;++n)settle();}
int run(int argc,char** argv){
 if(argc!=2)return 2;int ac=1;wxApp::SetInstance(new TestApp);
 if(!wxEntryStart(ac,argv)||!wxTheApp->CallOnInit())return 77;
 wxSocketBase::Initialize();setConfigPath(argv[1]);
 auto* config=new wxFileConfig("ArcadeSmoke","",wxString::FromUTF8(argv[1]),"",wxCONFIG_USE_LOCAL_FILE);wxConfigBase::Set(config);
 config->Write("/Station/Callsign","W1AW");config->Write("/Station/Locator","FN31");
 config->Write("/Modem/Enabled",false);config->Write("/Connection/Host","127.0.0.1");
 config->Write("/Connection/KissPort",48991L);config->Write("/Connection/CommandPort",48992L);
 config->Write("/Plugins/radio-arcade/Sends",false);config->Write("/Plugins/radio-arcade/Hands",false);config->Flush();
 auto* frame=new MainFrame;frame->Show();
 for(int n=0;n<500&&!arcadeTab(frame);++n)settle();
 auto* book=find<TabBook>(frame);
 bool pixel=false; for(int n=0;n<500&&!pixel;++n){settle(); for(size_t i=0;book&&i<book->GetPageCount();++i)pixel=pixel||book->GetPageText(i).Contains("PixelQSO");}
 bool prop=false; for(int n=0;n<500&&!prop;++n){settle();for(size_t i=0;book&&i<book->GetPageCount();++i)prop=prop||book->GetPageText(i).Contains("Propagation");}
 bool nav=book&&book->GetPageCount()==6&&book->GetPageText(0).Contains("Broadcast")&&book->GetPageText(1).Contains("Session")&&book->GetPageText(2).Contains("Files");
 bool started=arcadeTab(frame)&&pixel&&prop&&inspect(frame,"Ragtime Prop","Running")&&inspect(frame,"PixelQSO","Running")&&inspect(frame,"Radio Arcade","Running",true);close(frame);
 frame=new MainFrame;frame->Show();for(int n=0;n<30;++n)settle();
 bool disabled=!arcadeTab(frame)&&inspect(frame,"Radio Arcade","Off");close(frame);
 // A separately installed version stays in charge, even with a packaged copy.
 namespace fs=std::filesystem;fs::path local=std::string(argv[1])+".plugins/radio-arcade";fs::create_directories(local);
 std::ofstream(local/"plugin.json")<<R"({"id":"radio-arcade","name":"User Arcade Override","version":"test","api":1,"app":1,"run":["/usr/bin/false"],"start":"with_ragtime","uses":["tabs"]})";
 frame=new MainFrame;frame->Show();for(int n=0;n<30;++n)settle();
 bool override=inspect(frame,"User Arcade Override","Off");close(frame);
 wxSocketBase::Shutdown();wxEntryCleanup();
 std::fprintf(stderr,"Packaged Arcade: start=%d default navigation=%d persistent off=%d installed override=%d\n",started,nav,disabled,override);
 return started&&nav&&disabled&&override?0:1;
}
int main(int argc,char** argv){
#ifdef RAGTIME_EMBED_DATA2G
 return EmbeddedModem::runWithRuntime(argc,argv,run);
#else
 return run(argc,argv);
#endif
}
