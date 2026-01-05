#include <iostream>
#include <vector>
#include <string>
#include <cstdlib>
#include <ctime>
#include <thread>
#include <chrono>
#include <algorithm>
#include <iomanip>
#include <mutex>
#include <atomic>
#ifdef _WIN32
#include <windows.h>
#endif
#include <map>

using namespace std;
using Clock = chrono::system_clock;

class Simulator;
class AirlinePortal;
class StripePay;

enum class FlightType { COMMERCIAL, CARGO, EMERGENCY, MEDICAL, MILITARY };
string flightTypeName(FlightType t) {
    switch (t) {
        case FlightType::COMMERCIAL: return "COMM";
        case FlightType::CARGO:      return "CARGO";
        case FlightType::EMERGENCY:  return "EMERG";
        case FlightType::MEDICAL:    return "MED";
        case FlightType::MILITARY:   return "MIL";
    }
    return "UNK";
}
struct SpeedLimit {
    int minSpeed;
    int maxSpeed;
};
struct AVN {
    string id;
    string airline;
    string flightID;
    FlightType type;
    int recordedSpeed;
    int minSpeed;
    int maxSpeed;
    chrono::time_point<Clock> issuedAt;
    chrono::time_point<Clock> dueAt;
    double fineAmount;
    double serviceCharge;
    double totalAmount;
    bool paid;
    string status;
    string paymentMethod;
    chrono::time_point<Clock> paymentDate;
    string transactionID;
    
    bool isOverdue() const {
        return !paid && Clock::now() > dueAt;
    }
};
class AirlinePortal {
    private:
        vector<AVN>& avnDatabase;  // Reference to simulator's AVNs
        mutex& mtx;                // Reference to simulator's mutex
    
    public:
        AirlinePortal(vector<AVN>& avns, mutex& m) : avnDatabase(avns), mtx(m) {}
    
        // Authenticate using flight ID and issue time
        bool authenticate(const string& flightID, const time_t& issueTime) {
            lock_guard<mutex> lock(mtx);
            for (const auto& avn : avnDatabase) {
                auto avnTime = Clock::to_time_t(avn.issuedAt);
                if (avn.flightID == flightID && avnTime == issueTime) {
                    return true;
                }
            }
            return false;
        }
    
        // Get AVNs for a specific flight
        vector<AVN> getFlightAVNs(const string& flightID) {
            lock_guard<mutex> lock(mtx);
            vector<AVN> result;
            for (const auto& avn : avnDatabase) {
                if (avn.flightID == flightID) {
                    result.push_back(avn);
                }
            }
            return result;
        }
    
        // Update payment status
        bool processPayment(const string& avnID, const string& method) {
            lock_guard<mutex> lock(mtx);
            for (auto& avn : avnDatabase) {
                if (avn.id == avnID) {
                    avn.paid = true;
                    avn.paymentMethod = method;
                    avn.paymentDate = Clock::now();
                    avn.transactionID = "TX" + to_string(rand() % 900000 + 100000);
                    return true;
                }
            }
            return false;
        }
    };
    
    

   
struct Runway {
    string id;
    bool   isFree;
    int    releaseAt;
    int    occupiedBy;
    Runway(string i="") : id(i), isFree(true), releaseAt(0), occupiedBy(-1) {}
};
struct Flight {
    string      id;
    FlightType  type;
    string      op;
    string      direction;
    vector<string> phases;
    vector<int>    phaseDur;
    int         phaseIdx;
    int         phaseTime;
    int         speed;
    bool        highPrio;
    bool        allocated;
    bool        finished;
    string      runway;
    int         waitTime;
    bool        avnTriggered;
    bool        groundFault;

    Flight(): phaseIdx(0), phaseTime(0), speed(0), highPrio(false),
              allocated(false), finished(false), waitTime(0), avnTriggered(false), groundFault(false) {}
};


class StripePay {
    private:
        AirlinePortal& portal;
        Simulator& simulator;
        mutex& mtx;
    
    public:
        struct PaymentResult {
            bool success;
            string message;
            string transactionID;
        };
    
        StripePay(AirlinePortal& p, Simulator& s, mutex& m) 
            : portal(p), simulator(s), mtx(m) {}
    
        PaymentResult processPayment(const string& avnID, const string& flightID,
                                  FlightType type, double amount, const string& method);
    };



class Simulator {
public:
    Simulator()
      : simTime(0), arrCount(0), depCount(0), avnCount(0), emergCount(0), militaryCount(0), groundFaultCount(0), running(true) , portal(avns, mtx), 
      stripePay(portal, *this, mtx) 
    {
        srand(time(nullptr));
        rA = Runway("RWY-A"); rB = Runway("RWY-B"); rC = Runway("RWY-C");
        speedLimits["Holding"] = {400, 600};
        speedLimits["Approach"] = {240, 290};
        speedLimits["Landing"] = {30, 240};
        speedLimits["Taxi"] = {15, 30};
        speedLimits["At Gate"] = {0, 5};
        speedLimits["Takeoff Roll"] = {0, 290};
        speedLimits["Climb"] = {250, 463};
        srand(static_cast<unsigned int>(time(nullptr)));
        injectCargo();
    }
    friend class StripePay;  // Add this line

    void run() {
        radarThread = thread(&Simulator::radarLoop, this);
        while (simTime <= TOTAL) {
            {
                lock_guard<mutex> lk(mtx);
                generateScheduled();
                advancePhases();
                releaseRunways();
                checkForGroundFaults();
                allocateFlights();
            }
            renderDashboard();
            processUserCommands();
            this_thread::sleep_for(chrono::seconds(INTERVAL_SEC));
            simTime += INTERVAL;
        }
        running = false;
        if (radarThread.joinable()) radarThread.join();
        printFinalStats();
    }

    vector<AVN>& getAVNs() { return avns; }

    void processUserCommands() {
        string input;
        if (getline(cin, input)) {
            vector<string> tokens;
            istringstream iss(input);
            string token;
            
            while (iss >> token) {
                tokens.push_back(token);
            }
    
            if (tokens.empty()) return;
    
            if (tokens[0] == "VIEW" && tokens.size() >= 3) {
                // View AVNs for flight
                string flightID = tokens[1];
                string dateStr = tokens[2];
                
                // Convert dateStr to time_t (implementation omitted for brevity)
                time_t issueTime = parseDate(dateStr);
                
                if (portal.authenticate(flightID, issueTime)) {
                    auto flightAVNs = portal.getFlightAVNs(flightID);
                    cout << "\nAVNs for " << flightID << ":\n";
                    for (const auto& avn : flightAVNs) {
                        cout << avn.id << " | " << flightTypeName(avn.type) 
                             << " | " << (avn.paid ? "PAID" : avn.isOverdue() ? "OVERDUE" : "UNPAID")
                             << " | PKR " << avn.totalAmount << "\n";
                    }
                } else {
                    cout << "Authentication failed.\n";
                }
            }
            else if (tokens[0] == "PAY" && tokens.size() >= 6) {
                // Process payment
                string avnID = tokens[1];
                string flightID = tokens[2];
                FlightType type = static_cast<FlightType>(stoi(tokens[3]));
                double amount = stod(tokens[4]);
                string method = tokens[5];
                
                auto result = stripePay.processPayment(avnID, flightID, type, amount, method);
                cout << (result.success ? "Payment successful" : "Payment failed: " + result.message) << "\n";
                if (result.success) {
                    cout << "Transaction ID: " << result.transactionID << "\n";
                }
            }
        }
    }
    time_t parseDate(const string& dateStr) {
        tm tm = {};
        istringstream ss(dateStr);
        ss >> get_time(&tm, "%Y-%m-%d");
        return mktime(&tm);
    }
private:
    static constexpr int INTERVAL     = 3;
    static constexpr int TOTAL        = 300;
    static constexpr int INTERVAL_SEC = 1;
    static constexpr int R_DUR        = 60;
    static constexpr int MAX_FLTS     = 14;
    vector<AVN> avns;
    int simTime, arrCount, depCount, avnCount, emergCount, militaryCount, groundFaultCount;
    vector<Flight> flights;
    AirlinePortal portal;
    StripePay stripePay;
    vector<int>    waitQ;
    Runway rA, rB, rC;
    map<string, SpeedLimit> speedLimits;
    mutex mtx;
    atomic<bool> running;
    thread radarThread;
    void injectCargo() {
        Flight f;
        f.op        = "Arrival";
        f.type      = FlightType::CARGO;
        f.id        = "FedEx-001";
        f.direction = (rand()%2==0?"North":"South");
        initPhases(f);
        flights.push_back(f);
    }
    void initPhases(Flight &f) {
        if (f.op == "Arrival") {
            f.phases   = {"Holding","Approach","Landing","Taxi","At Gate"};
            f.phaseDur = {12,12,12,12,12};
        } else {
            f.phases   = {"At Gate","Taxi","Takeoff Roll","Climb"};
            f.phaseDur = {15,15,15,15};
        }
        f.phaseIdx  = 0;
        f.phaseTime = 0;
        updateSpeed(f);
    }
    void updateSpeed(Flight &f) {
        string p = f.phases[f.phaseIdx];
        auto limit = speedLimits.find(p);
        bool generateViolation = (rand() % 100 < 10);
        if (limit != speedLimits.end()) {
            int range = limit->second.maxSpeed - limit->second.minSpeed;
            
            if (generateViolation && range > 20) {
                bool tooSlow = (rand() % 2 == 0);
            
                if (tooSlow && limit->second.minSpeed > 0) {
                    int lowerBound = max(0, limit->second.minSpeed - 20);
                    if (lowerBound < limit->second.minSpeed) {
                        f.speed = rand() % (limit->second.minSpeed - lowerBound) + lowerBound;
                    } else {
                        f.speed = lowerBound;
                    }
                } else {
                    f.speed = limit->second.maxSpeed + 1 + rand() % 20;
                }
            } else {
                if (range > 0) {
                    f.speed = rand() % range + limit->second.minSpeed;
                } else {
                    f.speed = limit->second.minSpeed;
                }
            }
        } else {
            if (p == "Holding") {
                if (generateViolation) {
                    f.speed = (rand() % 2 == 0) ? (370 + rand() % 30) : (601 + rand() % 50);
                } else {
                    f.speed = rand() % 201 + 400;
                }
            } else if (p == "Approach") {
                if (generateViolation) {
                    f.speed = (rand() % 2 == 0) ? (200 + rand() % 40) : (291 + rand() % 30);
                } else {
                    f.speed = rand() % 51 + 240; 
                }
            } else if (p == "Landing") {
                if (generateViolation) {
                    f.speed = 31 + rand() % 20;
                } else {
                    f.speed = rand() % 31;
                }
            } else if (p == "Taxi") {
                if (generateViolation) {
                    f.speed = 31 + rand() % 15;
                } else {
                    f.speed = rand() % 16 + 15;
                }
            } else if (p == "At Gate") {
                f.speed = 0;
            } else if (p == "Takeoff Roll") {
                if (generateViolation) {
                    f.speed = 151 + rand() % 30;
                } else {
                    f.speed = rand() % 151;
                }
            } else if (p == "Climb") {
                if (generateViolation) {
                    f.speed = (rand() % 2 == 0) ? (200 + rand() % 50) : (465 + rand() % 50);
                } else {
                    f.speed = rand() % 214 + 250;
                }
            }
        }
    }
    void generateScheduled() {
        if (flights.size() >= MAX_FLTS) return;
        auto mk = [&](char d){
            if (flights.size() >= MAX_FLTS) return;
            Flight f;
            f.op = (d=='E'||d=='W'?"Departure":"Arrival");
            if (f.op=="Arrival") f.direction = (rand()%2==0?"North":"South");
            else                   f.direction = (rand()%2==0?"East":"West");
            if ((d=='N'&&rand()%100<10)||(d=='E'&&rand()%100<15)) {
                f.type      = FlightType::EMERGENCY;
                f.highPrio  = true;
                emergCount++;
            } else if (d=='S' && rand()%100<5) {
                f.type      = FlightType::MEDICAL;
                f.highPrio  = true;
            } else if (d=='W' && rand()%100<5) {
                f.type      = FlightType::MILITARY;
                f.highPrio  = true;
                militaryCount++;
            } else if (d=='W' && rand()%100<20) {
                f.type      = FlightType::CARGO;
                f.highPrio  = true;
            } else {
                f.type      = FlightType::COMMERCIAL;
            }
            string prefix = (f.type==FlightType::CARGO?"FEX":
                             f.type==FlightType::MEDICAL?"MED":
                             f.type==FlightType::MILITARY?"MIL":
                             f.type==FlightType::EMERGENCY?"EMR":"PIA");
            f.id = prefix + "-" + to_string(rand()%900+100);
            initPhases(f);
            flights.push_back(f);
        };
        if (simTime>0 && simTime%45==0) mk('N');
        if (simTime>0 && simTime%30==0) mk('S');
        if (simTime>0 && simTime%90==0) mk('E');
        if (simTime>0 && simTime%60==0) mk('W');
    }
    void advancePhases() {
        for (auto &f: flights) {
            if (f.finished) continue;
            f.phaseTime += INTERVAL;
            if (f.phaseTime >= f.phaseDur[f.phaseIdx]) {
                f.phaseTime -= f.phaseDur[f.phaseIdx];
                if (f.phaseIdx+1 < f.phases.size()) {
                    f.phaseIdx++;
                    updateSpeed(f);
                    f.avnTriggered = false;
                }
            }
        }
    }
    void checkForGroundFaults() {
        vector<int> toRemove;
        for (int i = 0; i < flights.size(); i++) {
            auto &f = flights[i];
            if (!f.finished && f.allocated && (f.phases[f.phaseIdx] == "Taxi" || f.phases[f.phaseIdx] == "At Gate")) {
                if (rand() % 100 < 4) {
                    string runwayId = f.runway;
                    Runway* r = nullptr;
                    if (runwayId == "RWY-A") r = &rA;
                    else if (runwayId == "RWY-B") r = &rB;
                    else if (runwayId == "RWY-C") r = &rC;
                    
                    if (r) {
                        cout << "\n*** GROUND FAULT: " << f.id << " removed from " 
                             << runwayId << " during " << f.phases[f.phaseIdx] << " ***\n";
                        r->isFree = true;
                        r->occupiedBy = -1;
                        f.finished = true;
                        f.allocated = false;
                        f.runway = "";
                        f.groundFault = true;
                        groundFaultCount++;
                        
                        if (f.op == "Arrival") arrCount++;
                        else depCount++;
                        
                        toRemove.push_back(i);
                    }
                }
            }
        }
        
        for (auto idx : toRemove) {
            auto it = find(waitQ.begin(), waitQ.end(), idx);
            if (it != waitQ.end()) {
                waitQ.erase(it);
            }
        }
    }
    void radarLoop() {
        while (running) {
            vector<int> flaggedFlights;
            {
                lock_guard<mutex> lk(mtx);
                for (size_t i = 0; i < flights.size(); i++) {
                    auto &f = flights[i];
                    if (f.finished || !f.allocated || f.avnTriggered) continue;
                    
                    string currentPhase = f.phases[f.phaseIdx];
                    if (speedLimits.find(currentPhase) != speedLimits.end()) {
                        auto limits = speedLimits[currentPhase];
                        
                        if (f.speed < limits.minSpeed || f.speed > limits.maxSpeed) {
                            flaggedFlights.push_back(i);
                            
                            cout << "\n[RADAR] Detected violation in flight " << f.id 
                                 << " (Phase: " << currentPhase 
                                 << ", Speed: " << f.speed 
                                 << ", Limits: " << limits.minSpeed << "-" << limits.maxSpeed 
                                 << ")\n";
                        }
                    }
                }
                
                for (int idx : flaggedFlights) {
                    auto &f = flights[idx];
                    string phase = f.phases[f.phaseIdx];
                    auto limits = speedLimits[phase];
                    generateAVN(f, limits.minSpeed, limits.maxSpeed);
                    f.avnTriggered = true;
                }
            }
            
            this_thread::sleep_for(chrono::milliseconds(500));
        }
    }
    void generateAVN(Flight &f, int lo, int hi) {
        AVN a;
        static int next = 1;
        a.id = "AVN-" + to_string(next++);
        a.airline       = f.id.substr(0, f.id.find('-'));
        a.flightID      = f.id;
        a.type          = f.type;
        a.recordedSpeed = f.speed;
        a.minSpeed      = lo;
        a.maxSpeed      = hi;
        a.issuedAt      = Clock::now();
        a.dueAt         = a.issuedAt + chrono::hours(24*3);
        double baseFine = (f.type == FlightType::COMMERCIAL) ? 500000.0 : 700000.0;
        a.fineAmount    = baseFine;
        a.serviceCharge = baseFine * 0.15;
        a.totalAmount   = a.fineAmount + a.serviceCharge;
        a.paid          = false;
        avns.push_back(a);
        avnCount++;
        cout << "\n*** AVN ISSUED: " << a.id << " (Flight: " << f.id << ") ***\n";
    }
    void releaseRunways() {
        auto rel=[&](Runway &r){ if (!r.isFree && simTime>=r.releaseAt) { auto &f=flights[r.occupiedBy]; f.finished=true; f.allocated=false; f.runway=""; if(f.op=="Arrival") arrCount++; else depCount++; r.isFree=true; r.occupiedBy=-1; }};
        rel(rA); rel(rB); rel(rC);
    }
    void checkForPreemption() {
        vector<int> emergencyFlights;
        for (int idx : waitQ) {
            if (flights[idx].type == FlightType::EMERGENCY) {
                emergencyFlights.push_back(idx);
            }
        }
        
        if (!emergencyFlights.empty() && !rA.isFree && !rB.isFree && !rC.isFree) {
            if (!rC.isFree && rC.occupiedBy >= 0) {
                auto &occupyingFlight = flights[rC.occupiedBy];
                if (occupyingFlight.type == FlightType::COMMERCIAL) {
                    preemptRunway(rC, "for emergency flight");
                    return;
                }
            }
            if (!rA.isFree && rA.occupiedBy >= 0) {
                auto &occupyingFlight = flights[rA.occupiedBy];
                
                if (occupyingFlight.type == FlightType::COMMERCIAL) {
                    preemptRunway(rA, "for emergency flight");
                    return;
                }
            }
            if (!rB.isFree && rB.occupiedBy >= 0) {
                auto &occupyingFlight = flights[rB.occupiedBy];
                
                if (occupyingFlight.type == FlightType::COMMERCIAL) {
                    preemptRunway(rB, "for emergency flight");
                    return;
                }
            }
            if (!rC.isFree && rC.occupiedBy >= 0) {
                auto &occupyingFlight = flights[rC.occupiedBy];
                
                if (occupyingFlight.type == FlightType::CARGO) {
                    preemptRunway(rC, "for emergency flight");
                }
            }
        }
    }
    void preemptRunway(Runway &r, const string &reason) {
        if (!r.isFree && r.occupiedBy >= 0) {
            auto &occupyingFlight = flights[r.occupiedBy];
            waitQ.push_back(r.occupiedBy);
            
            occupyingFlight.allocated = false;
            occupyingFlight.runway = "";
            
            cout << "\n*** PREEMPTION: " << flightTypeName(occupyingFlight.type) << " flight " 
                 << occupyingFlight.id << " removed from runway " << r.id << " " << reason << " ***\n";
            
            r.isFree = true;
            r.occupiedBy = -1;
        }
    }
    void allocateFlights() {
        checkForPreemption();
        for (int i=0; i<flights.size(); ++i) {
            auto &f = flights[i];
            if (f.allocated || f.finished) continue;
            if (tryAssign(i)) continue;
            if (find(waitQ.begin(), waitQ.end(), i)==waitQ.end()) waitQ.push_back(i);
        }
        processQueue();
    }
    bool tryAssign(int i) {
        auto &f = flights[i];
        if (f.type == FlightType::EMERGENCY) {
            if (rC.isFree) { bind(rC, i); return true; }
            if (rA.isFree) { bind(rA, i); return true; }
            if (rB.isFree) { bind(rB, i); return true; }
        }
        if ((f.type == FlightType::MEDICAL || f.type == FlightType::MILITARY) && rC.isFree) { 
            bind(rC, i); 
            return true; 
        }
        if (f.type == FlightType::CARGO && rC.isFree) { 
            bind(rC, i); 
            return true; 
        }
        if (f.op == "Arrival" && rA.isFree) { bind(rA, i); return true; }
        if (f.op == "Departure" && rB.isFree) { bind(rB, i); return true; }
        if (rC.isFree) { 
            bind(rC, i); 
            return true; 
        }
        return false;
    }
    void bind(Runway &r,int i) {
        r.isFree     = false;
        r.occupiedBy = i;
        r.releaseAt  = simTime + R_DUR;
        flights[i].allocated = true;
        flights[i].runway    = r.id;
    }
    void processQueue() {
        for(int idx:waitQ) flights[idx].waitTime += INTERVAL;
        sort(waitQ.begin(), waitQ.end(), [&](int a, int b) {
            auto &A = flights[a], &B = flights[b];
            bool aEmerg = (A.type == FlightType::EMERGENCY);
            bool bEmerg = (B.type == FlightType::EMERGENCY);
            if (aEmerg != bEmerg) return aEmerg;
            bool aMilMed = (A.type == FlightType::MILITARY || A.type == FlightType::MEDICAL);
            bool bMilMed = (B.type == FlightType::MILITARY || B.type == FlightType::MEDICAL);
            if (aMilMed != bMilMed) return aMilMed;
            bool aCargo = (A.type == FlightType::CARGO);
            bool bCargo = (B.type == FlightType::CARGO);
            if (aCargo != bCargo) return aCargo;
            return A.waitTime > B.waitTime;
        });
        vector<int> nxt;
        for(int idx : waitQ) {
            if(!flights[idx].allocated && !tryAssign(idx)) {
                nxt.push_back(idx);
            }
        }
        waitQ.swap(nxt);
    }
    void renderDashboard() {
        lock_guard<mutex> lk(mtx);
        #ifndef _WIN32
            std::cout << "\033[2J\033[H" << std::flush;
        #endif
        system("clear");
        cout<<"=== ATC Sim M1 === Time:"<<setw(3)<<simTime<<"s "
            <<"A:"<<arrCount<<" D:"<<depCount<<" E:"<<emergCount<<" M:"<<militaryCount
            <<" AVN:"<<avnCount<<" GF:"<<groundFaultCount<<"\n\n";
        cout<<left<<setw(6)<<"ID"<<setw(10)<<"Op"<<setw(8)<<"Dir"<<setw(8)<<"Type"<<setw(12)<<"Phase"<<setw(6)<<"Spd"<<setw(6)<<"Rwy"<<"Prio\n";
        cout<<string(70,'-')<<"\n";
        for(auto &f:flights) if(f.allocated && !f.finished) {
            cout<<left<<setw(6)<<f.id<<setw(10)<<f.op<<setw(8)<<f.direction<<setw(8)<<flightTypeName(f.type)
                <<setw(12)<<f.phases[f.phaseIdx]<<setw(6)<<f.speed<<setw(6)<<f.runway<<(f.highPrio?"*":"")<<"\n";
        }
        cout<<"\n[WaitQ]\n";
        for(int idx:waitQ) { auto &f = flights[idx]; cout<<left<<setw(6)<<f.id<<setw(10)<<f.op<<setw(8)<<f.direction<<setw(8)<<flightTypeName(f.type)
            <<" wait:"<<setw(3)<<f.waitTime<<"s"<<(f.highPrio?"*":"")<<"\n"; }
        cout<<"\n[Runways]\n";
        auto showOcc=[&](Runway&r){ return r.isFree?"FREE":string("by ")+flights[r.occupiedBy].id+" until "+to_string(r.releaseAt); };
        cout<<rA.id<<": "<<showOcc(rA)<<"\n"<<rB.id<<": "<<showOcc(rB)<<"\n"<<rC.id<<": "<<showOcc(rC)<<"\n";
        if(!avns.empty()){
            cout<<"\n[AVN Notice Table]\n";
            cout<<left<<setw(6)<<"AVN-ID"<<setw(8)<<"Airline"<<setw(8)<<"Flight"<<setw(8)<<"Type"
                <<setw(10)<<"RecSpd"<<setw(12)<<"Perm"<<setw(12)<<"Fine(PKR)"<<setw(12)<<"Total(PKR)"
                <<setw(12)<<"Issued"<<setw(12)<<"Due"<<"Status\n";
            cout<<string(110,'-')<<"\n";
            cout << "\n[Airline Portal Commands]\n";
            cout << "1. View AVNs for a flight (Format: VIEW [FlightID] [YYYY-MM-DD])\n";
            cout << "2. Pay AVN (Format: PAY [AVN-ID] [FlightID] [Type] [Amount] [Method])\n";
            cout << "   Types: 0=COMM, 1=CARGO, 2=EMERG, 3=MED, 4=MIL\n";
            cout << "   Methods: credit, bank, crypto\n";
            for(auto &a:avns){
                auto it=Clock::to_time_t(a.issuedAt);
                auto dt=Clock::to_time_t(a.dueAt);
                char ib[11], db[11];
                strftime(ib, sizeof(ib), "%Y-%m-%d", localtime(&it));
                strftime(db, sizeof(db), "%Y-%m-%d", localtime(&dt));
                
                string perm = to_string(a.minSpeed) + "-" + to_string(a.maxSpeed);
                char fineBuf[20], totalBuf[20];
                snprintf(fineBuf, sizeof(fineBuf), "%.0f", a.fineAmount);
                snprintf(totalBuf, sizeof(totalBuf), "%.0f", a.totalAmount);
                cout<<left<<setw(6)<<a.id<<setw(8)<<a.airline<<setw(8)<<a.flightID<<setw(8)<<flightTypeName(a.type)
                    <<setw(10)<<a.recordedSpeed<<setw(12)<<perm
                    <<setw(12)<<fineBuf<<setw(12)<<totalBuf
                    <<setw(12)<<ib<<setw(12)<<db<<(a.paid?"Paid":"Unpaid")<<"\n";
            }
        }
    }
    void printFinalStats() {
        cout<<"\n=== SIMULATION COMPLETE ===\n";
        cout<<"Arrivals:   "<<arrCount<<"\n";
        cout<<"Departures: "<<depCount<<"\n";
        cout<<"Emerg:      "<<emergCount<<"\n";
        cout<<"Military:   "<<militaryCount<<"\n";
        cout<<"AVN:        "<<avnCount<<"\n";
        cout<<"Ground Faults: "<<groundFaultCount<<"\n";
        cout<<"Waiting:    "<<waitQ.size()<<"\n";
        cout<<"TotalFlights:"<<flights.size()<<"\n";
        
        double totalFines = 0.0;
        double totalCommercialFines = 0.0;
        double totalCargoFines = 0.0;
        double totalMilitaryFines = 0.0;
        int commercialAVNs = 0;
        int cargoAVNs = 0;
        int militaryAVNs = 0;
        for (const auto& avn : avns) {
            totalFines += avn.totalAmount;
            
            if (avn.type == FlightType::CARGO) {
                totalCargoFines += avn.totalAmount;
                cargoAVNs++;
            } else if (avn.type == FlightType::MILITARY) {
                totalMilitaryFines += avn.totalAmount;
                militaryAVNs++;
            } else {
                totalCommercialFines += avn.totalAmount;
                commercialAVNs++;
            }
        }
        cout<<"Total Fines: PKR " << fixed << setprecision(0) << totalFines << "\n";
        cout<<"Commercial AVNs: " << commercialAVNs << " (PKR " << totalCommercialFines << ")\n";
        cout<<"Cargo AVNs: " << cargoAVNs << " (PKR " << totalCargoFines << ")\n";
        cout<<"Military AVNs: " << militaryAVNs << " (PKR " << totalMilitaryFines << ")\n";
        
        int totalCompletedFlights = arrCount + depCount;
        double violationRate = 0.0;
        if (totalCompletedFlights > 0) {
            violationRate = (double)avnCount / totalCompletedFlights * 100.0;
        }
        cout<<"Violation Rate: " << fixed << setprecision(1) << violationRate << "%\n";
        cout<<"\n=== PROCESSED FLIGHTS LIST ===\n";
        cout<<left<<setw(10)<<"ID"<<setw(10)<<"Operation"<<setw(8)<<"Dir"<<setw(8)<<"Type"
            <<setw(20)<<"Wait Time (s)"<<setw(15)<<"Ground Fault"<<"\n";
        cout<<string(71,'-')<<"\n";
        
        int totalWaitTime = 0;
        int processedCount = 0;
        
        for(auto &f : flights) {
            if(f.finished) {
                cout<<left<<setw(10)<<f.id<<setw(10)<<f.op<<setw(8)<<f.direction
                    <<setw(8)<<flightTypeName(f.type)<<setw(20)<<f.waitTime
                    <<setw(15)<<(f.groundFault ? "Yes" : "No")<<"\n";
                totalWaitTime += f.waitTime;
                processedCount++;
            }
        }
        double avgWaitTime = 0.0;
        if(processedCount > 0) {
            avgWaitTime = static_cast<double>(totalWaitTime) / processedCount;
        }
        
        cout<<"\n=== WAITING TIME STATISTICS ===\n";
        cout<<"Total flights processed: " << processedCount << "\n";
        cout<<"Total waiting time: " << totalWaitTime << " seconds\n";
        cout<<"Average waiting time: " << fixed << setprecision(2) << avgWaitTime << " seconds\n";
        cout<<"Ground Fault: " << groundFaultCount << "\n";
    }
};


    
    // Implement processPayment AFTER Simulator is fully defined
    StripePay::PaymentResult StripePay::processPayment(const string& avnID, const string& flightID,
                                                     FlightType type, double amount, const string& method) {
        lock_guard<mutex> lock(mtx);
        
        AVN* notice = nullptr;
        for (auto& avn : simulator.getAVNs()) {
            if (avn.id == avnID && avn.flightID == flightID && avn.type == type) {
                notice = &avn;
                break;
            }
        }
    
        if (!notice) {
            return {false, "AVN not found or doesn't match flight information", ""};
        }
    
        if (notice->paid) {
            return {false, "AVN has already been paid", ""};
        }
    
        if (abs(amount - notice->totalAmount) > 0.01) {
            return {false, "Payment amount doesn't match AVN total", ""};
        }
    
        bool paymentSuccess = (rand() % 100) < 90;
        if (paymentSuccess) {
            portal.processPayment(avnID, method);
            return {true, "Payment successful", notice->transactionID};
        }
        return {false, "Payment processing failed", ""};
    }


int main() {
    Simulator sim;
    sim.run();
    return 0;
}