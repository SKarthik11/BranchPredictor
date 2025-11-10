#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "sim_bp.h"

BranchPred::BranchPred() {
    total_count = 0;
    miss_count = 0;
}

void BranchPred::record_prediction(bool correct) {
    total_count++;
    if (!correct) {
        miss_count++;
    }
}

void BranchPred::report_stats() {
    printf("OUTPUT\n");
    printf("number of predictions:    %lu\n", total_count);
    printf("number of mispredictions: %lu\n", miss_count);
    
    double rate = 0.0;
    if (total_count > 0) {
        rate = (100.0 * miss_count) / total_count;
    }
    printf("misprediction rate:       %.2f%%\n", rate);
}

BimodalBP::BimodalBP(unsigned long int m) {
    unsigned long int entries = (1UL << m);
    mask_value = entries - 1;
    
    state_table.resize(entries, 2);
}

unsigned long int BimodalBP::extract_index(unsigned long int addr) {
    return (addr >> 2) & mask_value;
}

char BimodalBP::read_prediction(unsigned long int index) {
    if (state_table[index] >= 2) {
        return 't';
    } else {
        return 'n';
    }
}

void BimodalBP::adjust_state(unsigned long int index, char outcome) {
    if (outcome == 't') {
        if (state_table[index] < 3) {
            state_table[index] = state_table[index] + 1;
        }
    } else {
        if (state_table[index] > 0) {
            state_table[index] = state_table[index] - 1;
        }
    }
}

PredictionResult BimodalBP::predict_branch(unsigned long int addr) {
    PredictionResult result;
    result.table_index = extract_index(addr);
    result.prediction = read_prediction(result.table_index);
    result.was_correct = false;
    return result;
}

void BimodalBP::update_predictor(PredictionResult& result, char actual_outcome) {
    result.was_correct = (result.prediction == actual_outcome);
    record_prediction(result.was_correct);
    adjust_state(result.table_index, actual_outcome);
}

void BimodalBP::print_state() {
    printf("FINAL BIMODAL CONTENTS\n");
    unsigned long int limit = state_table.size();
    for (unsigned long int pos = 0; pos < limit; pos++) {
        printf("%lu\t%u\n", pos, state_table[pos]);
    }
}

GshareBP::GshareBP(unsigned long int m, unsigned long int n) {
    unsigned long int entries = (1UL << m);
    addr_mask = entries - 1;
    
    if (n > 0) {
        hist_mask = (1UL << n) - 1;
        shift_amount = m - n;
    } else {
        hist_mask = 0;
        shift_amount = 0;
    }
    
    history_reg = 0;
    state_table.resize(entries, 2);
}

unsigned long int GshareBP::compute_index(unsigned long int addr) {
    unsigned long int pc_value = (addr >> 2) & addr_mask;
    
    if (hist_mask == 0) {
        return pc_value;
    }
    
    unsigned long int upper_pc = (pc_value >> shift_amount) & hist_mask;
    unsigned long int lower_pc = pc_value & ((1UL << shift_amount) - 1);
    unsigned long int combined = upper_pc ^ history_reg;
    
    return (combined << shift_amount) | lower_pc;
}

char GshareBP::read_prediction(unsigned long int index) {
    if (state_table[index] >= 2) {
        return 't';
    } else {
        return 'n';
    }
}

void GshareBP::adjust_state(unsigned long int index, char outcome) {
    if (outcome == 't') {
        if (state_table[index] < 3) {
            state_table[index] = state_table[index] + 1;
        }
    } else {
        if (state_table[index] > 0) {
            state_table[index] = state_table[index] - 1;
        }
    }
}

void GshareBP::record_history(char outcome) {
    if (hist_mask == 0) {
        return;
    }
    
    history_reg = history_reg >> 1;
    
    if (outcome == 't') {
        unsigned long int high_bit = hist_mask ^ (hist_mask >> 1);
        history_reg = history_reg | high_bit;
    }
}

PredictionResult GshareBP::predict_branch(unsigned long int addr) {
    PredictionResult result;
    result.table_index = compute_index(addr);
    result.prediction = read_prediction(result.table_index);
    result.was_correct = false;
    return result;
}

void GshareBP::update_predictor(PredictionResult& result, char actual_outcome) {
    result.was_correct = (result.prediction == actual_outcome);
    record_prediction(result.was_correct);
    adjust_state(result.table_index, actual_outcome);
    record_history(actual_outcome);
}

void GshareBP::print_state() {
    printf("FINAL GSHARE CONTENTS\n");
    unsigned long int limit = state_table.size();
    for (unsigned long int pos = 0; pos < limit; pos++) {
        printf("%lu\t%u\n", pos, state_table[pos]);
    }
}

HybridBP::HybridBP(unsigned long int k, unsigned long int m1, unsigned long int n, unsigned long int m2) {
    unsigned long int selector_entries = (1UL << k);
    select_mask = selector_entries - 1;
    
    selection_table.resize(selector_entries, 1);
    
    predictor_b = new GshareBP(m1, n);
    predictor_a = new BimodalBP(m2);
}

unsigned long int HybridBP::get_selector_index(unsigned long int addr) {
    return (addr >> 2) & select_mask;
}

char HybridBP::check_selector(unsigned long int index) {
    if (selection_table[index] >= 2) {
        return 'b';
    } else {
        return 'a';
    }
}

void HybridBP::update_selector(DualPrediction& dual, char actual_outcome) {
    unsigned long int idx = dual.selector_index;
    
    if (dual.result_b.prediction == dual.result_a.prediction) {
        return;
    }
    
    bool b_correct = (dual.result_b.prediction == actual_outcome);
    bool a_correct = (dual.result_a.prediction == actual_outcome);
    
    if (b_correct && !a_correct) {
        if (selection_table[idx] < 3) {
            selection_table[idx] = selection_table[idx] + 1;
        }
    } else if (a_correct && !b_correct) {
        if (selection_table[idx] > 0) {
            selection_table[idx] = selection_table[idx] - 1;
        }
    }
}

PredictionResult HybridBP::predict_branch(unsigned long int addr) {
    last_dual.result_b = predictor_b->predict_branch(addr);
    last_dual.result_a = predictor_a->predict_branch(addr);
    last_dual.selector_index = get_selector_index(addr);
    
    char choice = check_selector(last_dual.selector_index);
    
    PredictionResult final_result;
    
    if (choice == 'b') {
        final_result = last_dual.result_b;
        final_result.prediction = last_dual.result_b.prediction;
    } else {
        final_result = last_dual.result_a;
        final_result.prediction = last_dual.result_a.prediction;
    }
    
    final_result.table_index = 0;  // Not used anymore
    last_dual.final_choice = choice;
    
    return final_result;
}

void HybridBP::update_predictor(PredictionResult& result, char actual_outcome) {
    result.was_correct = (result.prediction == actual_outcome);
    record_prediction(result.was_correct);
    
    if (last_dual.final_choice == 'b') {
        predictor_b->adjust_state(last_dual.result_b.table_index, actual_outcome);
    } else {
        predictor_a->adjust_state(last_dual.result_a.table_index, actual_outcome);
    }
    
    predictor_b->record_history(actual_outcome);
    
    update_selector(last_dual, actual_outcome);
}

void HybridBP::print_state() {
    printf("FINAL CHOOSER CONTENTS\n");
    unsigned long int limit = selection_table.size();
    for (unsigned long int pos = 0; pos < limit; pos++) {
        printf("%lu\t%u\n", pos, selection_table[pos]);
    }
    
    predictor_b->print_state();
    predictor_a->print_state();
}

int main(int argc, char* argv[]) {
    FILE *fp;
    char *trace_file;
    bp_params params;
    char outcome;
    unsigned long int addr;
    BranchPred* predictor = NULL;
    
    if (!(argc == 4 || argc == 5 || argc == 7)) {
        printf("Error: Wrong number of inputs:%d\n", argc-1);
        exit(EXIT_FAILURE);
    }
    
    params.bp_name = argv[1];
    
    if (strcmp(params.bp_name, "bimodal") == 0) {
        if (argc != 4) {
            printf("Error: %s wrong number of inputs:%d\n", params.bp_name, argc-1);
            exit(EXIT_FAILURE);
        }
        params.M2 = strtoul(argv[2], NULL, 10);
        trace_file = argv[3];
        printf("COMMAND\n%s %s %lu %s\n", argv[0], params.bp_name, params.M2, trace_file);
        
        predictor = new BimodalBP(params.M2);
        
    } else if (strcmp(params.bp_name, "gshare") == 0) {
        if (argc != 5) {
            printf("Error: %s wrong number of inputs:%d\n", params.bp_name, argc-1);
            exit(EXIT_FAILURE);
        }
        params.M1 = strtoul(argv[2], NULL, 10);
        params.N = strtoul(argv[3], NULL, 10);
        trace_file = argv[4];
        printf("COMMAND\n%s %s %lu %lu %s\n", argv[0], params.bp_name, params.M1, params.N, trace_file);
        
        predictor = new GshareBP(params.M1, params.N);
        
    } else if (strcmp(params.bp_name, "hybrid") == 0) {
        if (argc != 7) {
            printf("Error: %s wrong number of inputs:%d\n", params.bp_name, argc-1);
            exit(EXIT_FAILURE);
        }
        params.K = strtoul(argv[2], NULL, 10);
        params.M1 = strtoul(argv[3], NULL, 10);
        params.N = strtoul(argv[4], NULL, 10);
        params.M2 = strtoul(argv[5], NULL, 10);
        trace_file = argv[6];
        printf("COMMAND\n%s %s %lu %lu %lu %lu %s\n", argv[0], params.bp_name, 
               params.K, params.M1, params.N, params.M2, trace_file);
        
        predictor = new HybridBP(params.K, params.M1, params.N, params.M2);
        
    } else {
        printf("Error: Wrong branch predictor name:%s\n", params.bp_name);
        exit(EXIT_FAILURE);
    }
    
    fp = fopen(trace_file, "r");
    if (fp == NULL) {
        printf("Error: Unable to open file %s\n", trace_file);
        exit(EXIT_FAILURE);
    }
    
    char str[2];
    while (fscanf(fp, "%lx %s", &addr, str) != EOF) {
        outcome = str[0];
        
        PredictionResult result = predictor->predict_branch(addr);
        predictor->update_predictor(result, outcome);
    }
    
    fclose(fp);
    
    predictor->report_stats();
    predictor->print_state();
    
    delete predictor;
    
    return 0;
}