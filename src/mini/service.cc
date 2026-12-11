#include <bsm/libbsm.h>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/at_exit.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/scoped_file.h"
#include "base/functional/bind.h"
#include "base/path_service.h"
#include "base/run_loop.h"
#include "base/task/single_thread_task_executor.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/timer/timer.h"
#include "chrome/updater/mojom/updater_service.mojom.h"
#include "components/named_mojo_ipc_server/named_mojo_ipc_server.h"
#include "mojo/core/embedder/embedder.h"
#include "mojo/core/embedder/scoped_ipc_support.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace {
namespace ipc = named_mojo_ipc_server;
namespace m = updater::mojom;
using Service = m::UpdateService;
using Str = const std::string&;
using Lang = const std::optional<std::string>&;
using ObserverCallback = base::OnceCallback<void(mojo::PendingReceiver<m::StateChangeObserver>)>;

#ifdef MINI_TEST
constexpr char kEndpoint[] = "org.localtest.EdgeUpdater.update";
#else
constexpr char kEndpoint[] = "com.microsoft.EdgeUpdater.update";
#endif
constexpr char kVersion[] = "999.0.0.0";
constexpr char kAppId[] = "com.microsoft.edgemac";
constexpr char kBundle[] = "/Applications/Microsoft Edge.app";
constexpr int32_t kUpdateDenied = static_cast<int32_t>(0x80040813u);
constexpr int32_t kInstallDenied = static_cast<int32_t>(0x80040812u);

class FixedUpdater final : public Service {
 public:
  explicit FixedUpdater(base::RunLoop& loop)
      : idle_(FROM_HERE, base::Seconds(30), loop.QuitClosure()) { Touch(); }

  void Touch() { idle_.Reset(); }

  void GetVersion(GetVersionCallback cb) override { Finish(std::move(cb), kVersion); }
  void FetchPolicies(enterprise_companion::mojom::PolicyFetchReason, FetchPoliciesCallback cb) override {
    Finish(std::move(cb), 0);
  }
  void RegisterApp(m::RegistrationRequestPtr r, RegisterAppCallback cb) override {
    Finish(std::move(cb), r->app_id == kAppId ? 0 : -1);
  }
  void GetAppStates(GetAppStatesCallback cb) override {
    std::vector<m::AppStatePtr> apps;
    auto app = m::AppState::New();
    app->app_id = kAppId;
    app->ecp = base::FilePath(kBundle);
    apps.push_back(std::move(app));
    Finish(std::move(cb), std::move(apps));
  }
  void RunPeriodicTasks(RunPeriodicTasksCallback cb) override { Finish(std::move(cb)); }
  void UpdateAll(UpdateAllCallback cb) override { Deny(kAppId, std::move(cb)); }
  void Update(Str id, Str, Priority, PolicySameVersionUpdate, bool, Lang, UpdateCallback cb) override {
    Deny(id, std::move(cb));
  }
  void CheckForUpdate(Str id, Priority, PolicySameVersionUpdate, Lang, CheckForUpdateCallback cb) override {
    Deny(id, std::move(cb));
  }
  void Install(m::RegistrationRequestPtr r, Str, Str, Priority, Lang, InstallCallback cb) override {
    Deny(r->app_id, std::move(cb), kInstallDenied);
  }
  void RunInstaller(Str id, const base::FilePath&, Str, Str, Str, Lang, RunInstallerCallback cb) override {
    Deny(id, std::move(cb), kInstallDenied);
  }
  void CancelInstalls(Str) override { Touch(); }
  void GetUpdaterState(GetUpdaterStateCallback cb) override {
    auto state = m::UpdaterState::New();
    state->active_version = kVersion;
    Finish(std::move(cb), std::move(state));
  }
  void GetPoliciesJson(GetPoliciesJsonCallback cb) override { Finish(std::move(cb), "{}"); }

 private:
  template<class Callback, class... Args>
  void Finish(Callback cb, Args&&... args) {
    std::move(cb).Run(std::forward<Args>(args)...);
    Touch();
  }
  void Deny(Str id, ObserverCallback cb, int32_t code = kUpdateDenied) {
    mojo::Remote<m::StateChangeObserver> observer;
    std::move(cb).Run(observer.BindNewPipeAndPassReceiver());
    auto state = m::UpdateState::New();
    state->app_id = id;
    state->state = m::UpdateState::State::kUpdateError;
    state->error_category = ErrorCategory::kInstaller;
    state->error_code = code;
    observer->OnStateChange(std::move(state));
    observer->OnComplete(Result::kUpdateCheckFailed);
    Touch();
  }
  base::RetainingOneShotTimer idle_;
};
}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) return 64;
  std::string_view a(argv[1]), b(argv[2]);
  if (b == "--server") std::swap(a,b);
  if (a != "--server" || b != "--service=update") return 64;
  base::AtExitManager exit_manager;
  base::CommandLine::Init(argc, argv);
  // Advisory lock on the containing directory. No files or flags are changed.
  base::FilePath dir;
  if (!base::PathService::Get(base::DIR_EXE, &dir)) return 1;
  base::ScopedFD lock(open(dir.value().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (!lock.is_valid()) return 1;
  if (flock(lock.get(), LOCK_EX | LOCK_NB)) return errno == EWOULDBLOCK ? 0 : 1;

  base::SingleThreadTaskExecutor io(base::MessagePumpType::IO);
  base::ThreadPoolInstance::Create("Mini");
  base::ThreadPoolInstance::Get()->Start(base::ThreadPoolInstance::InitParams(2));
  mojo::core::Configuration config;
  config.is_broker_process = true;
  mojo::core::Init(config);
  mojo::core::ScopedIPCSupport support(io.task_runner(), mojo::core::ScopedIPCSupport::ShutdownPolicy::FAST);
  base::RunLoop loop;
  FixedUpdater service(loop);
  ipc::NamedMojoIpcServer<Service> server(
      ipc::EndpointOptions(kEndpoint, ipc::EndpointOptions::kUseIsolatedConnection),
      base::BindRepeating([](FixedUpdater* svc, const ipc::ConnectionInfo& peer) -> Service* {
        if (audit_token_to_euid(peer.audit_token) != geteuid()) return nullptr;
        svc->Touch();
        return svc;
      }, base::Unretained(&service)));
  server.StartServer();
  loop.Run();
  return 0;
}
