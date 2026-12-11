#include "components/named_mojo_ipc_server/named_mojo_ipc_server_client_util.h"
#include "base/at_exit.h"
#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/message_loop/message_pump_type.h"
#include "base/run_loop.h"
#include "base/task/single_thread_task_executor.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/time/time.h"
#include "chrome/updater/mojom/updater_service.mojom.h"
#include "mojo/core/embedder/embedder.h"
#include "mojo/core/embedder/scoped_ipc_support.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/platform/named_platform_channel.h"
#include "base/files/file_path.h"
#include <optional>
#include "mojo/public/cpp/system/isolated_connection.h"
namespace m = updater::mojom;
using S = m::UpdateService;


#include "base/check.h"
class Watch : public m::StateChangeObserver {
 public:
  explicit Watch(base::RunLoop& loop):loop_(loop){}
  mojo::Receiver<m::StateChangeObserver> receiver{this};
  int stage=0;
  uint32_t expected=0x80040813u;
  void OnStateChange(m::UpdateStatePtr state) override {
    CHECK(stage==0 && state->app_id=="com.microsoft.edgemac");
    CHECK(state->state==m::UpdateState::State::kUpdateError);
    CHECK(state->error_category==S::ErrorCategory::kInstaller);
    CHECK(uint32_t(state->error_code)==expected && state->extra_code1==0);
    stage=1;
  }
  void OnComplete(S::Result result) override {
    CHECK(stage==1 && result==S::Result::kUpdateCheckFailed);
    stage=2;
    loop_.Quit();
  }
  base::RunLoop& loop_;
};
int main(int argc,char** argv) {
  base::AtExitManager exit_manager;
  base::CommandLine::Init(argc,argv);
  base::SingleThreadTaskExecutor io(base::MessagePumpType::IO);
  base::ThreadPoolInstance::CreateAndStartWithDefaultParams("Mini");
  mojo::core::Configuration config;
  config.is_broker_process = true;
  mojo::core::Init(config);
  mojo::core::ScopedIPCSupport ipc(io.task_runner(),mojo::core::ScopedIPCSupport::ShutdownPolicy::FAST);
  base::RunLoop loop;
  mojo::IsolatedConnection connection;
  auto endpoint=named_mojo_ipc_server::ConnectToServer(base::CommandLine::ForCurrentProcess()->HasSwitch("isolated-test") ? "org.localtest.EdgeUpdater.update" : "com.microsoft.EdgeUpdater.update");
  if(!endpoint.is_valid()) return 2;
  mojo::Remote<S> service(mojo::PendingRemote<S>(connection.Connect(std::move(endpoint)),0));
  Watch watch(loop);
  auto cb=base::BindOnce([](Watch* w,mojo::PendingReceiver<m::StateChangeObserver> r){
      w->receiver.Bind(std::move(r));
    },base::Unretained(&watch));
  const auto& cmd = *base::CommandLine::ForCurrentProcess();
  if (cmd.HasSwitch("metadata")) {
    service->GetVersion(base::BindOnce([](const std::string& version) {
      CHECK(version == "999.0.0.0");
    }));
    service->GetAppStates(base::BindOnce([](Watch* w, std::vector<m::AppStatePtr> apps) {
      CHECK(apps.size()==1 && apps[0]->app_id=="com.microsoft.edgemac");
      CHECK(apps[0]->version==base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII("metadata"));
      w->stage=2;
      w->loop_.Quit();
    },base::Unretained(&watch)));
  } else if (cmd.HasSwitch("install")) {
    watch.expected=0x80040812u;
    auto r=m::RegistrationRequest::New();
    r->app_id="com.microsoft.edgemac";
    service->Install(std::move(r),"","",S::Priority::kForeground,std::nullopt,std::move(cb));
  } else if (cmd.HasSwitch("installer")) {
    watch.expected=0x80040812u;
    service->RunInstaller("com.microsoft.edgemac",base::FilePath("/nonexistent"),"","","",std::nullopt,std::move(cb));
  } else if (cmd.HasSwitch("all")) {
    service->UpdateAll(std::move(cb));
  } else if (cmd.HasSwitch("update"))
    service->Update("com.microsoft.edgemac","",S::Priority::kForeground,S::PolicySameVersionUpdate::kNotAllowed,false,std::nullopt,std::move(cb));
  else
    service->CheckForUpdate("com.microsoft.edgemac",S::Priority::kForeground,S::PolicySameVersionUpdate::kNotAllowed,std::nullopt,std::move(cb));
  io.task_runner()->PostDelayedTask(FROM_HERE,loop.QuitClosure(),base::Seconds(10));
  loop.Run();
  return watch.stage==2 ? 0 : 3;
}
