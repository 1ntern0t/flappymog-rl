#include <Python.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <SDL2/SDL_ttf.h>
#include <SDL2/SDL_mixer.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <random>
#include <string>
#include <vector>

static constexpr float FONT_SCALE = 1.3f;

static void sdlFail(const char* m) {
  SDL_Log("FATAL: %s | SDL: %s", m, SDL_GetError());
  std::exit(1);
}
static void imgFail(const char* m) {
  SDL_Log("FATAL: %s | IMG: %s", m, IMG_GetError());
  std::exit(1);
}
static void ttfFail(const char* m) {
  SDL_Log("FATAL: %s | TTF: %s", m, TTF_GetError());
  std::exit(1);
}
static void mixFail(const char* m) {
  SDL_Log("FATAL: %s | MIX: %s", m, Mix_GetError());
  std::exit(1);
}

static std::string nowISO() {
  std::time_t t = std::time(nullptr);
  char b[64];
  std::strftime(b, 64, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
  return b;
}

struct RNG {
  std::mt19937 g;
  RNG() {
    std::random_device rd;
    g.seed(rd());
  }
  int ir(int a, int b) {
    std::uniform_int_distribution<int> d(a, b);
    return d(g);
  }
  float fr(float a, float b) {
    std::uniform_real_distribution<float> d(a, b);
    return d(g);
  }
};

struct Texture {
  SDL_Texture* t = nullptr;
  int w = 0, h = 0;
  ~Texture() {
    if (t) {
      SDL_DestroyTexture(t);
    }
  }
  bool load(SDL_Renderer* r, const std::string& p) {
    if (t) {
      SDL_DestroyTexture(t);
      t = nullptr;
    }
    w = h = 0;
    SDL_Surface* s = IMG_Load(p.c_str());
    if (!s) {
      SDL_Log("IMG_Load %s: %s", p.c_str(), IMG_GetError());
      return false;
    }
    t = SDL_CreateTextureFromSurface(r, s);
    if (!t) {
      SDL_Log("CreateTexture %s: %s", p.c_str(), SDL_GetError());
      SDL_FreeSurface(s);
      return false;
    }
    w = s->w;
    h = s->h;
    SDL_FreeSurface(s);
    return true;
  }
};


struct AnimTex {
  std::vector<SDL_Texture*> frames;
  std::vector<int> delays_ms;
  int w = 0, h = 0;
  ~AnimTex() {
    clear();
  }
  void clear() {
    for (auto* f : frames) {
      if (f) {
        SDL_DestroyTexture(f);
      }
    }
    frames.clear();
    delays_ms.clear();
    w = h = 0;
  }
  bool load(SDL_Renderer* r, const std::string& path) {
    clear();
#if SDL_IMAGE_VERSION_ATLEAST(2, 6, 0)
    if (IMG_Animation* anim = IMG_LoadAnimation(path.c_str())) {
      w = anim->w;
      h = anim->h;
      int n = anim->count;
      frames.reserve(n);
      delays_ms.reserve(n);
      for (int i = 0; i < n; ++i) {
        SDL_Texture* tex = SDL_CreateTextureFromSurface(r, anim->frames[i]);
        if (!tex) {
          IMG_FreeAnimation(anim);
          return false;
        }
        frames.push_back(tex);
        delays_ms.push_back(std::max(10, anim->delays[i]));
      }
      IMG_FreeAnimation(anim);
      return true;
    }
#endif
    SDL_Surface* s = IMG_Load(path.c_str());
    if (!s) {
      SDL_Log("IMG_Load %s: %s", path.c_str(), IMG_GetError());
      return false;
    }
    SDL_Texture* tex = SDL_CreateTextureFromSurface(r, s);
    if (!tex) {
      SDL_Log("CreateTexture %s: %s", path.c_str(), SDL_GetError());
      SDL_FreeSurface(s);
      return false;
    }
    w = s->w;
    h = s->h;
    SDL_FreeSurface(s);
    frames = {tex};
    delays_ms = {1000 / 24};
    return true;
  }
  SDL_Texture* getFrame(double t) const {
    if (frames.empty()) {
      return nullptr;
    }
    if (frames.size() == 1) {
      return frames[0];
    }
    int total = 0;
    for (int d : delays_ms) {
      total += d;
    }
    int ms = int(std::fmod(t * 1000.0, (double)total));
    int acc = 0;
    for (size_t i = 0; i < delays_ms.size(); ++i) {
      acc += delays_ms[i];
      if (ms < acc) {
        return frames[i];
      }
    }
    return frames.back();
  }
};

struct Sfx {
  Mix_Chunk* c = nullptr;
  ~Sfx() {
    if (c) {
      Mix_FreeChunk(c);
    }
  }
  bool load(const std::string& p) {
    c = Mix_LoadWAV(p.c_str());
    if (!c) {
      SDL_Log("WAV %s: %s", p.c_str(), Mix_GetError());
      return false;
    }
    return true;
  }
  void play(int v = 100) {
    if (!c) {
      return;
    }
    Mix_VolumeChunk(c, v);
    Mix_PlayChannel(-1, c, 0);
  }
};

struct SpriteSheet {
  Texture* tex = nullptr;
  int cols = 1, rows = 1, fw = 0, fh = 0;
  void set(Texture* t) {
    tex = t;
    cols = 1;
    rows = 1;
    fw = fh = 0;
    if (!t || !t->t || t->w <= 0 || t->h <= 0) {
      return;
    }
    for (int N = 2; N <= 8; ++N) {
      if (t->w % N == 0) {
        cols = N;
        break;
      }
    }
    fw = t->w / cols;
    fh = t->h / rows;
  }
  SDL_Rect src(int i) const {
    int tot = rows * cols;
    if (tot <= 0) {
      return SDL_Rect{0, 0, 0, 0};
    }
    i = (i % tot + tot) % tot;
    int r = i / cols;
    int c = i % cols;
    return SDL_Rect{c * fw, r * fh, fw, fh};
  }
};

static void blitEx(SDL_Renderer* r,
                   SDL_Texture* t,
                   const SDL_Rect* s,
                   const SDL_Rect* d,
                   double ang = 0.0,
                   SDL_RendererFlip f = SDL_FLIP_NONE) {
  SDL_RenderCopyEx(r, t, s, d, ang, nullptr, f);
}
static void blitEx(SDL_Renderer* r,
                   Texture& tex,
                   const SDL_Rect* s,
                   const SDL_Rect* d,
                   double ang = 0.0,
                   SDL_RendererFlip f = SDL_FLIP_NONE) {
  SDL_RenderCopyEx(r, tex.t, s, d, ang, nullptr, f);
}

enum class Scene { MENU, OPTIONS, PLAYING, PAUSED, DEAD };
enum class BgMode { TILE, FULLSCREEN };
enum class BgChoice { STARS, CLASSIC, MP4 };

struct PipePair {
  float x = 0;
  float gapY = 0;
  float gapH = 180;
  bool scored = false;
};
struct Particle {
  float x, y, vx, vy, life, age;
  Uint8 r, g, b, a;
};


struct RLState {
  float dx = 0.0f;
  float dy = 0.0f;
  float vy = 0.0f;
  float gap = 0.0f;
};




class PythonBridge {
public:
  PythonBridge() {
    Py_Initialize();
    initBrainScript();
  }

  ~PythonBridge() {
    Py_Finalize();
  }

  bool isOk() const {
    return chooseFunc && observeFunc;
  }

  int chooseAction(const RLState& s) {
    if (!chooseFunc) {
      return 0;
    }
    PyObject* args = Py_BuildValue("(ffff)", s.dx, s.dy, s.vy, s.gap);
    if (!args) {
      PyErr_Print();
      return 0;
    }
    PyObject* res = PyObject_CallObject(chooseFunc, args);
    Py_DECREF(args);
    if (!res) {
      PyErr_Print();
      return 0;
    }
    long a = PyLong_AsLong(res);
    Py_DECREF(res);
    if (a != 0) {
      return 1;
    }
    return 0;
  }

  void observeTransition(const RLState& s,
                         int action,
                         float reward,
                         const RLState& next,
                         bool done) {
    if (!observeFunc) {
      return;
    }
    PyObject* args =
      Py_BuildValue("(ffff)if(ffff)i",
                    s.dx,
                    s.dy,
                    s.vy,
                    s.gap,
                    (int)action,
                    reward,
                    next.dx,
                    next.dy,
                    next.vy,
                    next.gap,
                    (int)(done ? 1 : 0));
    if (!args) {
      PyErr_Print();
      return;
    }
    PyObject* res = PyObject_CallObject(observeFunc, args);
    Py_DECREF(args);
    if (!res) {
      PyErr_Print();
      return;
    }
    Py_DECREF(res);
  }

  bool getStats(int& steps, int& states, int& episodes, float& lastReward) {
    if (!statsFunc) {
      return false;
    }
    PyObject* res = PyObject_CallObject(statsFunc, nullptr);
    if (!res) {
      PyErr_Print();
      return false;
    }
    long s = 0;
    long st = 0;
    long ep = 0;
    double lr = 0.0;
    if (!PyArg_ParseTuple(res, "llld", &s, &st, &ep, &lr)) {
      Py_DECREF(res);
      return false;
    }
    Py_DECREF(res);
    steps = (int)s;
    states = (int)st;
    episodes = (int)ep;
    lastReward = (float)lr;
    return true;
  }

private:
  PyObject* chooseFunc = nullptr;
  PyObject* observeFunc = nullptr;
  PyObject* statsFunc = nullptr;

  void initBrainScript() {
    const char* script = R"PYCODE(
import os
import pickle
import random

BRAIN_PATH = "flappy_brain.pkl"
q_table = {}

epsilon_start = 0.35
epsilon_end = 0.02
epsilon = epsilon_start

alpha = 0.08         # learning rate
gamma = 0.99         # discount factor
step_count = 0
episode = 0
last_reward = 0.0

def _bin_val(v, lo, hi, bins):
  if v < lo:
    v = lo
  if v > hi:
    v = hi
  step = (hi - lo) / float(bins)
  if step <= 0:
    return 0
  idx = int((v - lo) / step)
  if idx >= bins:
    idx = bins - 1
  if idx < 0:
    idx = 0
  return idx

def _disc_state(state):
  dx, dy, vy, gap = state
  return (
    _bin_val(dx, -1.0, 1.0, 8),
    _bin_val(dy, -1.0, 1.0, 8),
    _bin_val(vy, -1.5, 1.5, 8),
    _bin_val(gap, 0.0, 1.0, 4),
  )

def _load_brain():
  global q_table, step_count, episode, epsilon
  if os.path.exists(BRAIN_PATH):
    try:
      with open(BRAIN_PATH, "rb") as f:
        data = pickle.load(f)
      if isinstance(data, dict) and "q_table" in data:
        q_table = data.get("q_table", {})
        step_count = data.get("step_count", 0)
        episode = data.get("episode", 0)
        epsilon_loaded = data.get("epsilon", epsilon_start)
        if isinstance(epsilon_loaded, (float, int)):
          epsilon = float(epsilon_loaded)
      else:
        q_table = data
      print(f"[brain] Loaded brain with {len(q_table)} states, episodes={episode}, eps={epsilon:.3f}")
    except Exception as e:
      print("[brain] Could not load brain:", e)

def _save_brain():
  try:
    data = {
      "q_table": q_table,
      "step_count": step_count,
      "episode": episode,
      "epsilon": epsilon,
    }
    with open(BRAIN_PATH, "wb") as f:
      pickle.dump(data, f)
  except Exception as e:
    print("[brain] Could not save brain:", e)

_load_brain()

def choose_action(dx, dy, vy, gap):
  """Return 0 (no flap) or 1 (flap) given continuous state components."""
  global step_count, epsilon
  step_count += 1
  state = (dx, dy, vy, gap)
  ds = _disc_state(state)
  if random.random() < epsilon:
    return random.randint(0, 1)
  qs = q_table.get(ds, [0.0, 0.0])
  return 0 if qs[0] >= qs[1] else 1

def observe_transition(state, action, reward, next_state, done):
  """Update Q-table from transition and keep some debug counters."""
  global last_reward, episode, epsilon
  last_reward = float(reward)
  ds = _disc_state(state)
  dns = _disc_state(next_state)
  qs = q_table.get(ds, [0.0, 0.0])
  q_next = q_table.get(dns, [0.0, 0.0])
  action = int(action)
  if action < 0:
    action = 0
  if action > 1:
    action = 1
  best_next = max(q_next[0], q_next[1])
  target = reward + (0.0 if done else gamma * best_next)
  old = qs[action]
  qs[action] = old + alpha * (target - old)
  q_table[ds] = qs
  if done:
    episode += 1
    if epsilon > epsilon_end:
      epsilon = max(epsilon_end, epsilon * 0.995)
  if done or (step_count % 1000 == 0):
    _save_brain()

def get_brain_stats():
  """Return (step_count, num_states, episode_count, last_reward)."""
  return step_count, len(q_table), episode, float(last_reward)
)PYCODE";

    PyObject* mainMod = PyImport_AddModule("__main__");
    if (!mainMod) {
      PyErr_Print();
      return;
    }
    PyObject* globals = PyModule_GetDict(mainMod);
    if (!globals) {
      PyErr_Print();
      return;
    }
    if (PyRun_SimpleString(script) != 0) {
      PyErr_Print();
      return;
    }
    PyObject* choose = PyDict_GetItemString(globals, "choose_action");
    PyObject* observe = PyDict_GetItemString(globals, "observe_transition");
    PyObject* stats = PyDict_GetItemString(globals, "get_brain_stats");
    if (!choose || !observe) {
      SDL_Log("Python brain functions not found.");
      return;
    }
    Py_INCREF(choose);
    Py_INCREF(observe);
    chooseFunc = choose;
    observeFunc = observe;
    if (stats) {
      Py_INCREF(stats);
      statsFunc = stats;
    }
    SDL_Log("Embedded Python brain initialized.");
  }
};

struct Game {
  SDL_Window* win = nullptr;
  SDL_Renderer* ren = nullptr;
  int W = 960, H = 540;
  bool fullscreen = false;

  AnimTex bgClassic, bgStars;
  Texture floorTex, mog0, mogSheetTex, pipeTex;
  SpriteSheet mogSheet;
  TTF_Font* baseFont = nullptr;
  const char* FONT_PATH = "VCR_OSD_MONO_1.001.ttf";

  Sfx sWing, sPoint, sHit, sDie, sSwoosh;
  bool muted = false;

  BgChoice bgChoice = BgChoice::STARS;
  BgMode bgMode = BgMode::TILE;

  Scene scene = Scene::MENU;
  bool debug = false;
  bool running = true;

  float floorY = 0, scrollX = 0;
  float pipeWidth = 96, pipeSpeed = 220, pipeSpawnDist = 250;
  float kTopMargin = 60, kBottomMargin = 90;
  float kGapMin = 180, kGapMax = 180;

  float mogX = 0, mogY = 0, mogVY = 0;
  float gravity = 1400, flapImpulse = -420;
  float animTime = 0;
  float mogTargetH = 84, mogRadius = 22;
  float flapAnimTime = 0.0f, flapAnimDuration = 0.20f;

  std::vector<Particle> particles;
  std::vector<PipePair> pipes;

  int score = 0, hiscore = 0, maxCombo = 0;
  int pipesPassed = 0;

  RNG rng;
  Uint64 lastTicks = 0;
  double dt = 0;
  double slowMo = 1.0;
  double autosaveTimer = 0;

  std::string recordsFile = "records.csv";
  std::vector<std::string> recordsTail;

  int PIPE_CAP_SRC_H = 32;
  int PIPE_BODY_SRC_H = 0;

  PythonBridge brain;
  bool aiEnabled = true;
  RLState lastState;
  int lastAction = 0;
  bool hasLast = false;
  int prevScoreForRL = 0;

  int rlSteps = 0;
  int rlStates = 0;
  int rlEpisodes = 0;
  float rlLastReward = 0.0f;
  double statsTimer = 0.0;

  bool init() {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
      sdlFail("SDL_Init");
    }
    int imgFlags = IMG_INIT_PNG | IMG_INIT_JPG | IMG_INIT_TIF | IMG_INIT_WEBP;
    if ((IMG_Init(imgFlags) & imgFlags) == 0) {
      imgFail("IMG_Init");
    }
    if (TTF_Init() != 0) {
      ttfFail("TTF_Init");
    }
    if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 2048) < 0) {
      mixFail("Mix_OpenAudio");
    }

    win = SDL_CreateWindow("Flappy Mog — RL Training Edition",
                           SDL_WINDOWPOS_CENTERED,
                           SDL_WINDOWPOS_CENTERED,
                           W,
                           H,
                           SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
    if (!win) {
      sdlFail("CreateWindow");
    }
    ren = SDL_CreateRenderer(win,
                             -1,
                             SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) {
      sdlFail("CreateRenderer");
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);

    bgClassic.load(ren, "gfx/background.png");
    bgStars.load(ren, "gfx/colorglowstars.gif");
    if (!floorTex.load(ren, "gfx/floor.png")) {
      imgFail("floor.png");
    }
    if (!mog0.load(ren, "gfx/mog0degree.png")) {
      imgFail("mog0degree.png");
    }
    if (!mogSheetTex.load(ren, "gfx/mog90degrees.png")) {
      imgFail("mog90degrees.png");
    }
    if (!pipeTex.load(ren, "gfx/pipeportal.png")) {
      imgFail("pipeportal.png");
    }
    mogSheet.set(&mogSheetTex);

    PIPE_BODY_SRC_H = std::max(1, pipeTex.h - PIPE_CAP_SRC_H);

    baseFont = TTF_OpenFont(FONT_PATH, 48);
    if (!baseFont) {
      ttfFail(FONT_PATH);
    }

    sWing.load("sounds/sfx_wing.mp3");
    sPoint.load("sounds/sfx_point.mp3");
    sHit.load("sounds/sfx_hit.mp3");
    sDie.load("sounds/sfx_die.mp3");
    sSwoosh.load("sounds/sfx_swooshing.mp3");

    loadHi();
    ensureRecordsHeader();
    refreshRecordsTail();
    computeProportions();
    resetMenu();
    lastTicks = SDL_GetPerformanceCounter();
    prevScoreForRL = 0;

    if (!brain.isOk()) {
      SDL_Log("Warning: Python brain not fully initialized; AI will be disabled.");
      aiEnabled = false;
    }

    return true;
  }

  void shutdown() {
    saveHi();
    if (baseFont) {
      TTF_CloseFont(baseFont);
      baseFont = nullptr;
    }
    if (ren) {
      SDL_DestroyRenderer(ren);
      ren = nullptr;
    }
    if (win) {
      SDL_DestroyWindow(win);
      win = nullptr;
    }
    Mix_CloseAudio();
    TTF_Quit();
    IMG_Quit();
    SDL_Quit();
  }

  void loadHi() {
    std::ifstream in("hiscore.dat", std::ios::binary);
    if (!in) {
      hiscore = 0;
      return;
    }
    in.read((char*)&hiscore, sizeof(hiscore));
    if (!in) {
      hiscore = 0;
    }
  }
  void saveHi() {
    std::ofstream out("hiscore.dat", std::ios::binary | std::ios::trunc);
    if (out) {
      out.write((const char*)&hiscore, sizeof(hiscore));
    }
  }
  void ensureRecordsHeader() {
    std::ifstream t(recordsFile);
    if (t.good()) {
      return;
    }
    std::ofstream o(recordsFile, std::ios::app);
    o << "timestamp,score,maxCombo,pipesPassed,bg,mode\n";
  }
  void writeRecord() {
    std::ofstream o(recordsFile, std::ios::app);
    o << nowISO() << "," << score << "," << maxCombo << "," << pipesPassed
      << ","
      << (bgChoice == BgChoice::STARS
            ? "stars"
            : (bgChoice == BgChoice::CLASSIC ? "classic" : "mp4"))
      << ","
      << (bgMode == BgMode::TILE ? "tile" : "fullscreen") << "\n";
    o.flush();
    refreshRecordsTail();
  }

  void computeProportions() {
    SDL_GetWindowSize(win, &W, &H);
    floorY = H * 0.82f;
    float srcH = mogSheet.fh > 0 ? (float)mogSheet.fh : (float)mogSheetTex.h;
    float srcW = mogSheet.fw > 0 ? (float)mogSheet.fw : (float)mogSheetTex.w;
    float aspect = srcH > 0 ? srcW / srcH : 1.f;
    mogTargetH = std::max(48.0f, H * 0.085f);
    float mogW = mogTargetH * aspect;
    mogRadius = 0.28f * std::min(mogW, mogTargetH);
    pipeWidth = std::max(64.0f, W * 0.085f);

    float gapBase = mogTargetH * 3.0f;
    kGapMin = gapBase;
    kGapMax = gapBase;

    pipeSpawnDist = std::max(pipeWidth * 2.25f, W * 0.26f);
  }

  void toggleFullscreen() {
    fullscreen = !fullscreen;
    SDL_SetWindowFullscreen(win,
                            fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    computeProportions();
  }

  void resetMenu() {
    scene = Scene::MENU;
    debug = false;
    slowMo = 1.0;
    scrollX = 0;
    score = 0;
    pipesPassed = 0;
    maxCombo = 0;
    autosaveTimer = 0;
    mogX = W * 0.28f;
    mogY = H * 0.46f;
    mogVY = 0;
    animTime = 0;
    flapAnimTime = 0;
    particles.clear();
    pipes.clear();
    hasLast = false;
    prevScoreForRL = 0;
    whoosh();
  }

  void startGame() {
    scene = Scene::PLAYING;
    score = 0;
    pipesPassed = 0;
    maxCombo = 0;
    autosaveTimer = 0;
    scrollX = 0;
    mogX = W * 0.33f;
    mogY = H * 0.45f;
    mogVY = 0;
    animTime = 0;
    flapAnimTime = 0;
    particles.clear();
    pipes.clear();
    float x = W + 200;
    for (int i = 0; i < 6; ++i) {
      PipePair p;
      p.x = x;
      p.gapH = kGapMin;
      float minY = kTopMargin + p.gapH * 0.5f;
      float maxY = floorY - kBottomMargin - p.gapH * 0.5f;
      p.gapY = rng.fr(minY, maxY);
      p.scored = false;
      pipes.push_back(p);
      x += pipeSpawnDist;
    }
    hasLast = false;
    prevScoreForRL = 0;
  }

  void die() {
    hit();
    dieS();
    scene = Scene::DEAD;
    if (score > hiscore) {
      hiscore = score;
      saveHi();
    }
    writeRecord();
  }

  void wing() {
    if (!muted) {
      sWing.play();
    }
  }
  void point() {
    if (!muted) {
      sPoint.play();
    }
  }
  void hit() {
    if (!muted) {
      sHit.play();
    }
  }
  void dieS() {
    if (!muted) {
      sDie.play();
    }
  }
  void whoosh() {
    if (!muted) {
      sSwoosh.play();
    }
  }

  void handle(const SDL_Event& e) {
    if (e.type == SDL_QUIT) {
      running = false;
    } else if (e.type == SDL_KEYDOWN && !e.key.repeat) {
      switch (e.key.keysym.sym) {
        case SDLK_ESCAPE:
          running = false;
          break;
        case SDLK_f:
          toggleFullscreen();
          break;
        case SDLK_m:
          muted = !muted;
          break;
        case SDLK_d:
          debug = !debug;
          break;
        case SDLK_SPACE:
          if (scene == Scene::MENU) {
            startGame();
            whoosh();
          } else if (scene == Scene::PLAYING) {
            if (!aiEnabled) {
              flap();
            }
          } else if (scene == Scene::OPTIONS) {
            scene = Scene::MENU;
            whoosh();
          }
          break;
        case SDLK_p:
          if (scene == Scene::PLAYING) {
            scene = Scene::PAUSED;
          } else if (scene == Scene::PAUSED) {
            scene = Scene::PLAYING;
          }
          break;
        case SDLK_o:
          if (scene == Scene::MENU) {
            refreshRecordsTail();
            scene = Scene::OPTIONS;
          }
          break;
        case SDLK_b:
          if (scene == Scene::OPTIONS) {
            bgMode = (bgMode == BgMode::TILE ? BgMode::FULLSCREEN
                                             : BgMode::TILE);
          }
          break;
        case SDLK_TAB:
          if (scene == Scene::OPTIONS) {
            cycleBg();
          }
          break;
        case SDLK_r:
          if (scene == Scene::DEAD) {
            resetMenu();
          }
          break;
        case SDLK_h:
          if (scene == Scene::OPTIONS) {
            hiscore = 0;
            saveHi();
          }
          break;
        case SDLK_a:
          aiEnabled = !aiEnabled;
          SDL_Log("AI toggled: %s", aiEnabled ? "ON" : "OFF");
          break;
      }
    } else if (e.type == SDL_WINDOWEVENT) {
      if (e.window.event == SDL_WINDOWEVENT_RESIZED ||
          e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
        computeProportions();
      }
    }
  }

  void cycleBg() {
    if (bgChoice == BgChoice::STARS) {
      bgChoice = BgChoice::CLASSIC;
    } else if (bgChoice == BgChoice::CLASSIC) {
      bgChoice = BgChoice::MP4;
    } else {
      bgChoice = BgChoice::STARS;
    }
  }

  void flap() {
    if (scene != Scene::PLAYING) {
      return;
    }
    mogVY = flapImpulse;
    wing();
    flapAnimTime = flapAnimDuration;
  }

  void updDt() {
    Uint64 n = SDL_GetPerformanceCounter();
    Uint64 f = SDL_GetPerformanceFrequency();
    dt = double(n - lastTicks) / double(f);
    if (dt > 0.035) {
      dt = 0.035;
    }
    lastTicks = n;
  }

  bool inter(const SDL_FRect& a, const SDL_FRect& b) {
    if (a.x + a.w <= b.x) {
      return false;
    }
    if (b.x + b.w <= a.x) {
      return false;
    }
    if (a.y + a.h <= b.y) {
      return false;
    }
    if (b.y + b.h <= a.y) {
      return false;
    }
    return true;
  }

  void spawnBurst(float x, float y, SDL_Color c) {
    for (int i = 0; i < 24; ++i) {
      float a = rng.fr(0, 6.2831f);
      float s = rng.fr(60, 160);
      particles.push_back(Particle{x,
                                   y,
                                   std::cos(a) * s,
                                   std::sin(a) * s,
                                   rng.fr(0.3f, 0.7f),
                                   0,
                                   c.r,
                                   c.g,
                                   c.b,
                                   255});
    }
  }

  PipePair* findNextPipe() {
    PipePair* best = nullptr;
    float bestX = 1e9f;
    for (auto& p : pipes) {
      float px = p.x;
      if (px + pipeWidth >= mogX - mogRadius && px < bestX) {
        bestX = px;
        best = &p;
      }
    }
    if (!best && !pipes.empty()) {
      best = &pipes[0];
    }
    return best;
  }

  RLState buildState() {
    RLState st;
    if (H <= 0 || W <= 0) {
      return st;
    }
    PipePair* np = findNextPipe();
    if (np) {
      float gH = np->gapH;
      float gapMid = np->gapY;
      float dx = (np->x - mogX) / (float)W;
      float dy = (gapMid - mogY) / (float)H;
      float gapN = gH / (float)H;
      float vyN = mogVY / 800.0f;
      st.dx = dx;
      st.dy = dy;
      st.vy = vyN;
      st.gap = gapN;
    }
    return st;
  }

  void step() {
    updDt();
    double edt = dt * (scene == Scene::PLAYING ? slowMo : 1.0);

    if (scene == Scene::MENU) {
      scrollX += pipeSpeed * edt * 0.5;
      animTime += edt;
      return;
    }
    if (scene == Scene::OPTIONS) {
      scrollX += pipeSpeed * edt * 0.2;
      animTime += edt * 0.5;
      return;
    }
    if (scene == Scene::PAUSED) {
      return;
    }
    if (scene == Scene::DEAD) {
      if (mogY < floorY - 8) {
        mogVY += gravity * edt;
        mogY += mogVY * edt;
      }
      scrollX += pipeSpeed * edt * 0.25;
      animTime += edt;
      return;
    }

    animTime += edt;
    scrollX += pipeSpeed * edt;

    mogVY += gravity * edt;
    mogY += mogVY * edt;
    if (mogY < 0) {
      mogY = 0;
    }
    if (mogY + mogRadius > floorY) {
      mogY = floorY - mogRadius;
      die();
      return;
    }
    if (flapAnimTime > 0) {
      flapAnimTime = std::max(0.0f, float(flapAnimTime - edt));
    }

    for (auto& p : pipes) {
      p.x -= pipeSpeed * edt;
    }
    while (!pipes.empty() && pipes.front().x + pipeWidth < -50) {
      pipes.erase(pipes.begin());
      PipePair np;
      float rx = pipes.empty() ? (float)W : pipes.back().x;
      np.x = rx + pipeSpawnDist;
      np.gapH = kGapMin;
      float minY = kTopMargin + np.gapH * 0.5f;
      float maxY = floorY - kBottomMargin - np.gapH * 0.5f;
      np.gapY = rng.fr(minY, maxY);
      np.scored = false;
      pipes.push_back(np);
    }

    SDL_FRect mogR{mogX - mogRadius * 0.9f,
                   mogY - mogRadius * 0.9f,
                   mogRadius * 1.8f,
                   mogRadius * 1.8f};
    for (auto& p : pipes) {
      float px = p.x;
      float gH = p.gapH;
      float gapTop = p.gapY - gH * 0.5f;
      float gapBot = p.gapY + gH * 0.5f;
      SDL_FRect top{px, 0, pipeWidth, gapTop};
      SDL_FRect bot{px, gapBot, pipeWidth, floorY - gapBot};
      if (inter(top, mogR) || inter(bot, mogR)) {
        spawnBurst(mogX, mogY, SDL_Color{255, 80, 80, 255});
        die();
        return;
      }
      if (!p.scored && (px + pipeWidth * 0.5f) < (mogX - mogRadius)) {
        p.scored = true;
        ++score;
        ++pipesPassed;
        maxCombo = std::max(maxCombo, score);
        point();
        spawnBurst(px + pipeWidth * 0.5f, p.gapY, SDL_Color{120, 255, 180, 255});
      }
    }

    for (auto& pt : particles) {
      pt.age += edt;
      pt.x += pt.vx * edt;
      pt.y += pt.vy * edt;
      pt.a = (Uint8)std::max(0.f, 255.f * (1.f - pt.age / pt.life));
    }
    particles.erase(
      std::remove_if(particles.begin(),
                     particles.end(),
                     [&](const Particle& p) { return p.age >= p.life; }),
      particles.end());

    autosaveTimer += edt;
    if (autosaveTimer > 10.0) {
      writeRecord();
      autosaveTimer = 0.0;
    }

    if (aiEnabled && brain.isOk()) {
      statsTimer += edt;
      if (statsTimer > 0.5) {
        brain.getStats(rlSteps, rlStates, rlEpisodes, rlLastReward);
        statsTimer = 0.0;
      }
    }
  }

  void drawBackground() {
    SDL_Texture* tex = nullptr;
    int bw = 0, bh = 0;
    if (bgChoice == BgChoice::STARS && !bgStars.frames.empty()) {
      tex = bgStars.getFrame(animTime);
      bw = bgStars.w;
      bh = bgStars.h;
    } else if (bgChoice == BgChoice::CLASSIC && !bgClassic.frames.empty()) {
      tex = bgClassic.getFrame(animTime);
      bw = bgClassic.w;
      bh = bgClassic.h;
    } else if (bgChoice == BgChoice::MP4) {
#ifndef USE_FFMPEG
      static bool noted = false;
      if (!noted) {
        SDL_Log("MP4 selected but not compiled with -DUSE_FFMPEG; fallback to stars.");
        noted = true;
      }
      tex = bgStars.getFrame(animTime);
      bw = bgStars.w;
      bh = bgStars.h;
#else
#endif
    }
    if (!tex) {
      SDL_SetRenderDrawColor(ren, 12, 14, 18, 255);
      SDL_RenderClear(ren);
      return;
    }

    if (bgMode == BgMode::FULLSCREEN) {
      SDL_Rect d{0, 0, W, H};
      SDL_RenderCopy(ren, tex, nullptr, &d);
    } else {
      if (bw <= 0 || bh <= 0) {
        SDL_Rect d{0, 0, W, H};
        SDL_RenderCopy(ren, tex, nullptr, &d);
        return;
      }
      int tx = W / bw + 3, ty = H / bh + 2;
      int baseX = -int(scrollX) % bw;
      if (baseX > 0) {
        baseX -= bw;
      }
      for (int y = 0; y < ty; ++y) {
        for (int x = 0; x < tx; ++x) {
          SDL_Rect d{baseX + x * bw, y * bh, bw, bh};
          SDL_RenderCopy(ren, tex, nullptr, &d);
        }
      }
    }
  }

  void drawFloor() {
    int fw = floorTex.w, fh = floorTex.h;
    int y = int(floorY);
    int tiles = W / fw + 3;
    int baseX = -int(scrollX) % fw;
    for (int i = -1; i < tiles; ++i) {
      SDL_Rect d{baseX + i * fw, y, fw, fh};
      blitEx(ren, floorTex, nullptr, &d);
    }
  }

  void drawPipeColumn(int x, int y, int height) {
    if (height <= 0) {
      return;
    }

    const int srcW = pipeTex.w;
    const int capH = PIPE_CAP_SRC_H;
    const int bodyH = PIPE_BODY_SRC_H;

    SDL_Rect srcBody{0, 0, srcW, bodyH};
    SDL_Rect srcCap{0, bodyH, srcW, capH};

    if (height <= capH) {
      SDL_Rect d{x, y, (int)pipeWidth, height};
      blitEx(ren, pipeTex, &srcCap, &d);
      return;
    }

    int bodySpan = height - capH;
    int filled = 0;
    while (filled < bodySpan) {
      int chunk = std::min(bodyH, bodySpan - filled);
      SDL_Rect s{srcBody.x, bodyH - chunk, srcBody.w, chunk};
      SDL_Rect d{x, y + bodySpan - filled - chunk, (int)pipeWidth, chunk};
      blitEx(ren, pipeTex, &s, &d);
      filled += chunk;
    }

    SDL_Rect dcap{x, y + bodySpan, (int)pipeWidth, capH};
    blitEx(ren, pipeTex, &srcCap, &dcap);
  }

  void drawPipes() {
    float pulse = 0.5f + 0.5f * std::sin(animTime * 4.0f);
    Uint8 glow = (Uint8)(180 + 75 * pulse);
    SDL_SetTextureBlendMode(pipeTex.t, SDL_BLENDMODE_ADD);
    SDL_SetTextureColorMod(pipeTex.t, glow, (Uint8)200, (Uint8)255);

    for (auto& p : pipes) {
      float pxf = p.x;
      float gH = p.gapH;
      float gapTop = p.gapY - gH * 0.5f;
      float gapBot = p.gapY + gH * 0.5f;
      int px = (int)std::round(pxf);
      int topH = (int)std::max(0.0f, gapTop);
      int botY = (int)std::round(gapBot);
      int botH = std::max(0, (int)std::round(floorY) - botY);

      drawPipeColumn(px, 0, topH);
      drawPipeColumn(px, botY, botH);
    }

    SDL_SetTextureBlendMode(pipeTex.t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureColorMod(pipeTex.t, 255, 255, 255);
  }

  void drawMog() {
    int frames = std::max(1, mogSheet.cols * mogSheet.rows);
    int frame = 0;
    if (flapAnimTime > 0) {
      frame = 1 +
              int((flapAnimTime / flapAnimDuration) * (frames - 1)) %
                (frames - 1);
      frame = std::min(frames - 1, std::max(1, frame));
    }
    SDL_Rect src = mogSheet.src(frame);
    float ar = src.h ? (float)src.w / src.h : 1.f;
    float h = mogTargetH;
    float w = h * ar;
    SDL_Rect d{(int)std::round(mogX - w * 0.5f),
               (int)std::round(mogY - h * 0.5f),
               (int)std::round(w),
               (int)std::round(h)};
    blitEx(ren, *mogSheet.tex, &src, &d, mogVY * -0.05, SDL_FLIP_NONE);
  }

  void drawParticles() {
    for (const auto& p : particles) {
      SDL_SetRenderDrawColor(ren, p.r, p.g, p.b, p.a);
      SDL_Rect r{(int)p.x, (int)p.y, 3, 3};
      SDL_RenderFillRect(ren, &r);
    }
  }

  void drawTextCentered(const std::string& s,
                        float cx,
                        float cy,
                        SDL_Color c,
                        int pt) {
    pt = static_cast<int>(pt * FONT_SCALE);
    if (pt < 1) {
      pt = 1;
    }

    TTF_Font* f = TTF_OpenFont(FONT_PATH, pt);
    if (!f) {
      SDL_Log("TTF fail %s", FONT_PATH);
      return;
    }

    SDL_Surface* surf = TTF_RenderUTF8_Blended(f, s.c_str(), c);
    if (!surf) {
      TTF_CloseFont(f);
      return;
    }
    SDL_Texture* tx = SDL_CreateTextureFromSurface(ren, surf);
    int tw, th;
    SDL_QueryTexture(tx, nullptr, nullptr, &tw, &th);
    SDL_FreeSurface(surf);
    SDL_Rect d{ (int)(cx - tw * 0.5f), (int)(cy - th * 0.5f), tw, th };
    SDL_RenderCopy(ren, tx, nullptr, &d);
    SDL_DestroyTexture(tx);

    TTF_CloseFont(f);
  }

  void drawTextLeft(const std::string& s,
                    int x,
                    int y,
                    SDL_Color c,
                    int pt) {
    pt = static_cast<int>(pt * FONT_SCALE);
    if (pt < 1) {
      pt = 1;
    }

    TTF_Font* f = TTF_OpenFont(FONT_PATH, pt);
    if (!f) {
      SDL_Log("TTF fail %s", FONT_PATH);
      return;
    }

    SDL_Surface* surf = TTF_RenderUTF8_Blended(f, s.c_str(), c);
    if (!surf) {
      TTF_CloseFont(f);
      return;
    }
    SDL_Texture* tx = SDL_CreateTextureFromSurface(ren, surf);
    int tw, th;
    SDL_QueryTexture(tx, nullptr, nullptr, &tw, &th);
    SDL_FreeSurface(surf);
    SDL_Rect d{ x, y, tw, th };
    SDL_RenderCopy(ren, tx, nullptr, &d);
    SDL_DestroyTexture(tx);

    TTF_CloseFont(f);
  }

  void drawHUD() {
    drawTextCentered(std::to_string(score),
                     W * 0.5f,
                     H * 0.06f,
                     SDL_Color{255, 255, 255, 255},
                     64);
    drawTextCentered("P:Pause  M:Mute  F:Fullscreen  O:Options  A:Toggle AI",
                     W * 0.5f,
                     H * 0.12f,
                     SDL_Color{210, 255, 220, 200},
                     18);
    if (aiEnabled && brain.isOk()) {
      drawTextCentered("[AI BRAIN ACTIVE]",
                       W * 0.87f,
                       H * 0.06f,
                       SDL_Color{180, 255, 180, 220},
                       16);
      std::string s1 = "AI steps: " + std::to_string(rlSteps) +
                       "  states: " + std::to_string(rlStates);
      std::string s2 = "AI episodes: " + std::to_string(rlEpisodes) +
                       "  lastR: " + std::to_string((double)rlLastReward);
      drawTextLeft(s1,
                   10,
                   (int)(H * 0.18f),
                   SDL_Color{180, 220, 255, 220},
                   16);
      drawTextLeft(s2,
                   10,
                   (int)(H * 0.22f),
                   SDL_Color{180, 220, 255, 220},
                   16);
    }
  }

  void drawMenu() {
    drawFloor();
    float wob = std::sin(animTime * 1.8f) * 6.0f;
    drawTextCentered("FLAPPY MOG — RL TRAINING",
                     W * 0.5f,
                     H * 0.20f + wob,
                     SDL_Color{180, 255, 200, 255},
                     64);
    drawTextCentered("AI autoplay: toggle A, then just watch it learn.",
                     W * 0.5f,
                     H * 0.26f,
                     SDL_Color{220, 240, 255, 230},
                     20);
    drawTextCentered("Space: Play (manual)  |  O: Options  |  F: Fullscreen  |  A: Toggle AI  |  Esc: Quit",
                     W * 0.5f,
                     H * 0.31f,
                     SDL_Color{220, 240, 255, 230},
                     18);

    float scale = std::min(W / 1920.0f, H / 1080.0f);
    int artW = (int)(mog0.w * 0.126f * (0.7f + 0.3f * scale));
    int artH = (int)(mog0.h * 0.126f * (0.7f + 0.3f * scale));
    SDL_Rect a{(int)(W * 0.08f), (int)(H * 0.47f - artH * 0.5f), artW, artH};
    blitEx(ren, mog0, nullptr, &a);

    SDL_Rect src = mogSheet.src(0);
    int h = (int)(mogTargetH * 0.9f);
    int w = (int)(h * (src.h ? (float)src.w / src.h : 1.f));
    float bob = std::sin(animTime * 2.4f) * 10.0f;
    SDL_Rect d{(int)(W * 0.62f), (int)(H * 0.48f + bob), w, h};
    blitEx(ren, *mogSheet.tex, &src, &d);

    drawTextCentered("Hi-Score: " + std::to_string(hiscore),
                     W * 0.5f,
                     H * 0.62f,
                     SDL_Color{250, 230, 120, 255},
                     32);
  }

  std::vector<std::string> readLastLines(const std::string& p, int n) {
    std::ifstream in(p);
    std::vector<std::string> a, o;
    if (!in.good()) {
      return o;
    }
    std::string s;
    while (std::getline(in, s)) {
      a.push_back(s);
    }
    int st = std::max(0, (int)a.size() - n);
    for (int i = st; i < (int)a.size(); ++i) {
      o.push_back(a[i]);
    }
    return o;
  }

  void refreshRecordsTail() {
    recordsTail = readLastLines(recordsFile, 10);
  }

  void drawOptions() {
    drawFloor();
    drawTextCentered("OPTIONS
                     W * 0.5f,
                     H * 0.12f,
                     SDL_Color{180, 255, 200, 255},
                     40);
    std::string bgStr =
      std::string("Background: ") +
      (bgChoice == BgChoice::STARS
         ? "colorglowstars.gif"
         : (bgChoice == BgChoice::CLASSIC ? "classic" : "mp4 (stub)"));
    drawTextCentered(bgStr,
                     W * 0.5f,
                     H * 0.22f,
                     SDL_Color{220, 255, 240, 255},
                     26);
    std::string modeStr =
      std::string("Mode: ") + (bgMode == BgMode::TILE ? "TILED" : "FULLSCREEN");
    drawTextCentered(modeStr,
                     W * 0.5f,
                     H * 0.28f,
                     SDL_Color{220, 255, 240, 255},
                     26);
    drawTextCentered(
      "TAB: toggle background   |   B: toggle mode   |   H: reset hiscore   |   Space: back",
      W * 0.5f,
      H * 0.34f,
      SDL_Color{200, 230, 255, 220},
      20);

    float y = H * 0.44f;
    drawTextCentered("Recent Records (CSV tail)",
                     W * 0.5f,
                     y,
                     SDL_Color{150, 255, 150, 255},
                     24);
    y += 30;
    for (const auto& s : recordsTail) {
      drawTextCentered(s, W * 0.5f, y, SDL_Color{120, 255, 120, 200}, 18);
      y += 22;
    }
    drawTextCentered("Press Space to return",
                     W * 0.5f,
                     H * 0.92f,
                     SDL_Color{230, 230, 230, 210},
                     22);
  }

  void drawPaused() {
    drawTextCentered("Paused",
                     W * 0.5f,
                     H * 0.36f,
                     SDL_Color{200, 230, 255, 255},
                     72);
    drawTextCentered("Press P to resume",
                     W * 0.5f,
                     H * 0.46f,
                     SDL_Color{230, 230, 230, 255},
                     28);
  }

  void drawGameOver() {
    drawTextCentered("Game Over",
                     W * 0.5f,
                     H * 0.36f,
                     SDL_Color{255, 120, 120, 255},
                     72);
    drawTextCentered("R: Menu  |  Space (from Menu): Start",
                     W * 0.5f,
                     H * 0.46f,
                     SDL_Color{240, 240, 240, 255},
                     24);
    drawTextCentered("Score: " + std::to_string(score) + "   |   Hi-Score: " +
                       std::to_string(hiscore),
                     W * 0.5f,
                     H * 0.54f,
                     SDL_Color{255, 240, 170, 255},
                     28);
  }

  void drawDebug() {
    SDL_SetRenderDrawColor(ren, 255, 40, 40, 160);
    SDL_Rect r{(int)(mogX - mogRadius * 0.9f),
               (int)(mogY - mogRadius * 0.9f),
               (int)(mogRadius * 1.8f),
               (int)(mogRadius * 1.8f)};
    SDL_RenderDrawRect(ren, &r);
  }

  void draw() {
    SDL_SetRenderDrawColor(ren, 6, 8, 10, 255);
    SDL_RenderClear(ren);
    drawBackground();
    if (scene == Scene::MENU) {
      drawMenu();
    } else if (scene == Scene::OPTIONS) {
      drawOptions();
    } else {
      drawPipes();
      drawFloor();
      drawMog();
      drawParticles();
      drawHUD();
      if (debug) {
        drawDebug();
      }
      if (scene == Scene::PAUSED) {
        drawPaused();
      }
      if (scene == Scene::DEAD) {
        drawGameOver();
      }
    }
    SDL_RenderPresent(ren);
  }

  void run() {
    SDL_Event e;
    while (running) {
      while (SDL_PollEvent(&e)) {
        handle(e);
      }

      if (scene == Scene::PLAYING && aiEnabled && brain.isOk()) {
        RLState st = buildState();
        int action = brain.chooseAction(st);
        if (action == 1 &&
            mogY > 60.0f &&
            mogY < floorY - 80.0f) {
          flap();
        }
        lastState = st;
        lastAction = action;
        hasLast = true;
      }

      Scene prevScene = scene;
      step();
      Scene newScene = scene;

      if (aiEnabled && brain.isOk() && hasLast &&
          (newScene == Scene::PLAYING || newScene == Scene::DEAD)) {
        RLState nextState = buildState();

        float reward = -0.002f;

        float nextDyAbs = std::fabs(nextState.dy);
        float dxAbs = std::fabs(nextState.dx);
        if (dxAbs > 1.0f) {
          dxAbs = 1.0f;
        }
        float proximity = 1.0f - dxAbs;

        float centerReward = 1.0f - std::min(nextDyAbs, 1.0f);
        reward += 0.8f * centerReward * proximity;

        if (score > prevScoreForRL) {
          reward += 10.0f * (score - prevScoreForRL);
        }

        if (lastAction == 1) {
          reward -= 0.005f;
        }

        if (newScene == Scene::DEAD && prevScene == Scene::PLAYING) {
          reward -= 25.0f;
        }

        if (reward > 20.0f) {
          reward = 20.0f;
        } else if (reward < -20.0f) {
          reward = -20.0f;
        }

        bool done = (newScene == Scene::DEAD);
        brain.observeTransition(lastState, lastAction, reward, nextState, done);
        prevScoreForRL = score;
        if (done) {
          hasLast = false;
        }
      }

      if (aiEnabled && brain.isOk()) {
        if (scene == Scene::MENU) {
          startGame();
        } else if (scene == Scene::DEAD) {
          resetMenu();
          startGame();
        }
      }

      draw();
    }
  }
};

int main(int argc, char** argv) {
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
  Game g;
  if (!g.init()) {
    return 1;
  }
  g.run();
  g.shutdown();
  return 0;
}
