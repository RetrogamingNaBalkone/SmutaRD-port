// Sample a live route copy before an enemy has time to move away or die.
// Both route tools run one branch at a time, outside the campaign recorder.
namespace {
struct BranchSpawns {
    inline static std::set<std::pair<int,int>> verified;
    inline static std::set<int> present;
    inline static int group;
    inline static std::set<int> initial;
    BranchSpawns(int symbol,const Gameplay &before) {
        if (recordFrame) throw std::runtime_error("Nested route recording");
        group=symbol;
        initial.clear();
        for (size_t i=0;i<before.actors.size();++i)
            if (before.active[i] && before.actors[i].kind==9) initial.insert(before.actors[i].symbol);
        present.clear();
        recordFrame=[](const InputFrame &, const Gameplay &game, const View &, const World &world) {
            const auto &objects=*world.objects;
            for (unsigned char symbol:objects.encounterGroups[group]) {
                if (initial.count(symbol) || present.count(symbol)) continue;
                for (size_t i=0;i<objects.items.size();++i) {
                    const auto &a=objects.items[i];
                    if (a.kind!=9 || a.symbol!=symbol) continue;
                    if (game.active[i] && game.enemyHealth[i]>0 &&
                        game.enemyAtCell(int(a.y)*world.width+int(a.x))==int(i))
                        present.insert(symbol);
                    break;
                }
            }
        };
    }
    ~BranchSpawns() { recordFrame=nullptr; }
    void commit(int level) const {
        for (int id:present) {
            verified.emplace(level,id);
            std::cerr << "spawn " << level << "/" << group << " enemy " << id << '\n';
        }
    }
    static bool covers(const std::set<std::pair<int,int>> &needed) {
        bool ok=true;
        for (const auto &key:needed) if (!verified.count(key)) {
            std::cerr << "missing spawn " << key.first << "/" << key.second << '\n';
            ok=false;
        }
        return ok;
    }
};
}
