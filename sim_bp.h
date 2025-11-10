#ifndef SIM_BP_H
#define SIM_BP_H

#include <vector>

typedef struct bp_params{
    unsigned long int K;
    unsigned long int M1;
    unsigned long int M2;
    unsigned long int N;
    char*             bp_name;
}bp_params;

struct PredictionResult {
    char prediction;
    unsigned long int table_index;
    bool was_correct;
};

class BranchPred {
protected:
    unsigned long int total_count;
    unsigned long int miss_count;
    
    void record_prediction(bool correct);
    
public:
    BranchPred();
    
    virtual PredictionResult predict_branch(unsigned long int addr) = 0;
    virtual void update_predictor(PredictionResult& result, char actual_outcome) = 0;
    virtual void print_state() = 0;
    
    void report_stats();
};

class BimodalBP : public BranchPred {
    friend class HybridBP;
    
private:
    std::vector<unsigned char> state_table;
    unsigned long int mask_value;
    
    unsigned long int extract_index(unsigned long int addr);
    char read_prediction(unsigned long int index);
    void adjust_state(unsigned long int index, char outcome);
    
public:
    BimodalBP(unsigned long int m);
    
    PredictionResult predict_branch(unsigned long int addr);
    void update_predictor(PredictionResult& result, char actual_outcome);
    void print_state();
};

class GshareBP : public BranchPred {
    friend class HybridBP;
    
private:
    std::vector<unsigned char> state_table;
    unsigned long int addr_mask;
    unsigned long int hist_mask;
    unsigned long int shift_amount;
    unsigned long int history_reg;
    
    unsigned long int compute_index(unsigned long int addr);
    char read_prediction(unsigned long int index);
    void adjust_state(unsigned long int index, char outcome);
    void record_history(char outcome);
    
public:
    GshareBP(unsigned long int m, unsigned long int n);
    
    PredictionResult predict_branch(unsigned long int addr);
    void update_predictor(PredictionResult& result, char actual_outcome);
    void print_state();
};

class HybridBP : public BranchPred {
private:
    BimodalBP* predictor_a;
    GshareBP* predictor_b;
    std::vector<unsigned char> selection_table;
    unsigned long int select_mask;
    
    struct DualPrediction {
        PredictionResult result_a;
        PredictionResult result_b;
        unsigned long int selector_index;
        char final_choice;
    };
    
    DualPrediction last_dual;
    
    unsigned long int get_selector_index(unsigned long int addr);
    char check_selector(unsigned long int index);
    void update_selector(DualPrediction& dual, char actual_outcome);
    
public:
    HybridBP(unsigned long int k, unsigned long int m1, unsigned long int n, unsigned long int m2);
    
    PredictionResult predict_branch(unsigned long int addr);
    void update_predictor(PredictionResult& result, char actual_outcome);
    void print_state();
};

#endif