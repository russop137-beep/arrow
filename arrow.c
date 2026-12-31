# include <stdio.h>
# include <stdlib.h>
# include <stdint.h>
# include <stdbool.h>
# include <string.h>
# include <assert.h>
# include <unistd.h>

/* ======================================================================
 * CAN messages can be defined and allocated.
 * Signals are partition of CAN messages in defined window (start + 
 * len bit).
 * Signals can be set implying CAN frames to be modified.
 * Only CAN frames can be sent.
 *
 * Flow of simulation:
 * - Declare CAN_frame
 * - Define as many signals as  wanted.
 * - Set a defined signal to a wanted value.
 * - Send CAN_frame with all the signals values defined.
 * ==================================================================== */

/* ============================ GLOBAL VARIABLES ====================== */
# define MAX_CAN_FRAME_LEN 	64  // bytes - CAN FD max def by protocol
# define MIN_MASK_SIZE 		64  // bit - initial mask size
# define MAX_MASK_SIZE		512 // bit - worst case scanerio 64*8
# define BIT_IN_BYTE 		8   // bit - data for conversions
# define MAX_LINE_LEN 		256 // characters - lenght of commands 
# define MAX_WORDS 		8   // words - max words per command	
# define MAX_LEN_NFD		8   // bytes - xam elngth for non fd 

/* ============================ STRUCTURES ============================ */
typedef struct CAN_signal {
	bool 		is_little_endian; // std lit-endian (LSB at bit 0)
	uint16_t 	bit_start;	  // Frame up to 64 bytes -> 511
	size_t  	bit_len;	  // use size for lenght variables
	char 		*name;
	struct 		CAN_signal *next; // linked list queque
} CAN_signal;

typedef struct CAN_frame {
	int 		ref_count;
	uint32_t 	can_id;			// max 29-bit if extended.
	bool 		is_fd;
	size_t 		payload_len; 		// num of bytes
	char		*name;			// reference also by name
	uint8_t 	*payload;		// pointer = location of memory.
	struct 		CAN_signal *head;	// head of the linked list.
	struct 		CAN_frame *next;	// linked list to allow name search.
} CAN_frame;

/* ============================ OBJECT ALLOCATORS ===================== */

/* --- ALLOCATION REMINDER:
 * Initially allocate the memory for the whole structure.
 * This will include the ADDRESS of where the payload/string name is 
 * stored.
 * Then it is necessary to allocate the memeory inside where that 
 * address is pointing.
 * So the first malloc saves where the data is, 
 * the second reservs the room for the data itself.
 */

/* Creates CAN_frame object. Check covers only validity, nature check by wrapper function. 
 * - Library (object allocator: does this make sens for a CAN Frame? 
 * - Wrapper: Can this be converted into a value? */
CAN_frame *createCanFrameObj(char *name, uint32_t can_id, size_t payload_len, bool is_fd) {
	/* can_id length check */
	if(can_id > 0x1FFFFFFF){
		fprintf(stderr, "Error: can id lenght exceeds 29 bits.\n");
		return NULL;
	}	

	/* name_check */
	if(name == NULL) {
		fprintf(stderr, "Error: Invalid NULL frame name.\n");
		return NULL;
	}
	if(name[0] == '\0') {
		fprintf(stderr, "Error: Empty frame name.\n");
		return NULL;
	}
	
	/* payload length check */
	if(payload_len > MAX_CAN_FRAME_LEN){
		fprintf(stderr, "Payload set overexceeds maximum supported: (%d).\n", 
		MAX_CAN_FRAME_LEN);
		return NULL;
	}
	if(payload_len == 0) {
		fprintf(stderr, "Error: Invalid NULL payload lenght.\n");
		return NULL;
	}

	/* fd length bare minimum check. */
	if(!is_fd){
		if(payload_len > MAX_LEN_NFD){
			fprintf(stderr, "Error: Not FD frame with more than 8 bytes.\n");
			return NULL;
		}
	}

	/* After checks, allocation can be done. If fails, exit applciaiton for safety. */
	CAN_frame *frame = malloc(sizeof(CAN_frame));
	if(!frame) {
		fprintf(stderr, "Error: malloc failed for CAN_frame.\n");
		exit(1);
	}

	frame->can_id = can_id;
	frame->is_fd = is_fd;
	frame->payload_len = payload_len;

	frame->payload = malloc(payload_len);
	if(!frame->payload) {
		fprintf(stderr, "Error: malloc failed for payload.\n");
		free(frame);
		exit(1);
	}
	/* Initialise payload to zero. */
	memset(frame->payload, 0, payload_len);
	frame->ref_count = 1;

	frame->name = malloc(strlen(name) + 1);
	if(!frame->name){
		fprintf(stderr, "Error: malloc failed for frame name.\n");
		free(frame->payload);
		free(frame);
		exit(1);
	}
	memcpy(frame->name, name, strlen(name) + 1); 
	
	frame->head = NULL;
	frame->next = NULL;

	return frame;
}


/* Function that associate a certain signal into the frame window. */
CAN_signal *defSignal(CAN_frame *frame, char *name, uint16_t bit_start, size_t bit_len, bool is_little_endian) {
	if(bit_len == 0) {
		fprintf(stderr, "Error: signal lenght NULL.\n");
		return NULL;
	}
	if(bit_start > frame->payload_len * BIT_IN_BYTE){
		fprintf(stderr, "Error: signal starting bit exceeds frame lenght.\n");
		return NULL;
	}
	if(bit_len > frame->payload_len * BIT_IN_BYTE - bit_start){
		fprintf(stderr, "Error: signal starting bit let signal lenght to exceeds frame length.\n");
		return NULL;
	}

	if(!name){
		fprintf(stderr, "Error: signal name invalid.\n");
		return NULL;
	}

	CAN_signal *sig = malloc(sizeof(CAN_signal));
	if(!sig) {
		fprintf(stderr, "Error: malloc failed for CAN_signal.\n");
		exit(1);
	}

	sig->is_little_endian = is_little_endian;
	sig->bit_start = bit_start;
	sig->bit_len = bit_len;
	sig->name = malloc(strlen(name) + 1);

	if(!sig->name){
		free(sig);
		fprintf(stderr, "Error: malloc failed for signal name.\n");
		exit(1);
	}

	memcpy(sig->name, name, strlen(name) + 1);

	sig->next = frame->head;
	frame->head = sig;
	return sig;
}

/* ========================== FREE FUNCTIONS ========================== */

/* Free the CAN_frame object: Firstly release the signals, 
 * then free the whole frame. 
 * Set as static to avoid the user to direcly call it. 
 * Freeing while being sent coudl lead to garbage collection 
 * and bug after-free-use. */
static void freeCanFrame(CAN_frame *frame){
	CAN_signal *walker = frame->head;
	CAN_signal *next;
	while(walker != NULL) {
		next = walker->next;
		free(walker->name);
		free(walker);
		walker = next;
	}

	free(frame->payload);
	free(frame->name);
	free(frame);
}

/* Dereference the CAN_frame object. */
void releaseCanFrame(CAN_frame *frame){
	if(frame == NULL) return;

	assert(frame->ref_count > 0);
	frame->ref_count--;
	if(frame->ref_count == 0) freeCanFrame(frame);
}
/* ===================== BASIC OPERATION FUNCTIONS ==================== */

/* -------------------------------------------------------------------- 
 * Function that actually sets the signal value inside the CAN_Frame.
 * It ahs been observed that there could be signals whose value 
 * exceeds 255.
 * In fact it was assumed no standard lenght of signals 
 * and this decision will be preserved.
 *
 * CONTRACT OF USE:
 * - Standard convection = Intel: little endian -> LSB is bit 0 of byte 0.
 * - If big endian -> reverse only the bytes where the signal lives.
 * -------------------------------------------------------------------- */

/* [BITWISE OPERATION]:
 * - Identify the bit position to be changed [bit_pos].
 * - Shift the selected bit as LSB [>> (i % 8)].
 * - Inject the corrispondance bit of the value 
 *   in the selected bit [v >> LSB].
 * - Point only the LSB and cancel all the others 
 *   (& 1 -> AND 0001).
 * - Update to previous position: shift again for 
 *   the bit position done. v << bit_pos
 *
 * [Bitwise bit extract & shift]:
 *  1) Byte at bit_pos (e.g. i % 8) -> shift right to LSB:
 *      ___ ___ ___ ___ ___ ___ ___ ___
 *     | 7 | 6 | 5 | 4 | 3 | 2 | 1 | 0 |
 *                       |  (bit_pos)
 *                       v  >> bit_pos
 *
 *  2) Mask LSB (& 1) to isolate single bit [b]:
 *      ___ ___ ___ ___ ___ ___ ___ ___
 *     | 0 | 0 | 0 | 0 | 0 | 0 | 0 | b |  (& 1)
 *      --- --- --- --- --- --- --- ---
 *                                   |
 *                                   v  << bit_pos(or targetshift)
 *
 *  3) Shift back to target position:
 *      ___ ___ ___ ___ ___ ___ ___ ___
 *     | . | . | b | . | . | . | . | . |
 *      --- --- --- --- --- --- --- ---  
 *
 * This permits to handles values and inject new ones. */ 
CAN_frame *setSignal(CAN_frame *frame, CAN_signal *sig, const uint8_t *value){
	/* bytes indexed where the signals lives (payload window) */
	uint8_t first = sig->bit_start / BIT_IN_BYTE;
	uint8_t last = (sig->bit_start + sig->bit_len - 1) / BIT_IN_BYTE;

	for(size_t i = 0; i < sig->bit_len ; i++) {
		/* Calculate which bit of the value has to be injected */
		uint8_t v = (value[i / BIT_IN_BYTE] >> (i % BIT_IN_BYTE)) & 1;

		/* Bit and byte index that are beeing modified. */
		uint16_t pos = sig->bit_start + i;
		uint8_t byte_pos = pos / BIT_IN_BYTE;
		uint8_t bit_pos = pos % BIT_IN_BYTE;

		/* If big endian -> swap bytes where the signal lives
		 * This is done by pointing from the bytes remaning
		 * To cover the whole frame of the signal
		 * Starting from the first byte of the signal
		 */
		if(!sig->is_little_endian) byte_pos = first + last - byte_pos;

		/* inject bit value: shift number of bits+select latest */
		frame->payload[byte_pos] = (frame->payload[byte_pos] & ~(1U << (bit_pos))) | (v << (bit_pos));
	}
	return frame;
}


/* Check for channel validity. */
bool checkChannel(char *chn){
	if(!chn) {
		fprintf(stderr, "Error: channel name invalid.\n");
		return false;
	} else {
		return true;
	}
}

void sendCanFrame(CAN_frame *frame, char *chn){
	bool chn_ok = checkChannel(chn);
	if (!chn_ok) return;
	
	/* It is necessary to send the whole CAN frame. 
	 * Broken payload coudl lead to undefiend behaviour. 
	 * HYPTH: Command nevers exceeds 256 chars. */
	char str[MAX_LINE_LEN];
	
	// number of character written
	int n = 0; 	

	n += snprintf(str + n, sizeof(str) - n, "%s", "cansend ");
	
	n += snprintf(str + n, sizeof(str) - n, "%s", chn);
	
	n += snprintf(str + n, sizeof(str) - n, "%s", " ");
	if(frame->can_id > 0x7FF){
		n += snprintf(str + n, sizeof(str) - n, "%08X", frame->can_id);	
	} else {
		n += snprintf(str + n, sizeof(str) - n, "%03X", frame->can_id);
	}
	
	if(frame->is_fd) {
		n += snprintf(str + n, sizeof(str) - n, "%s", "##");
	} else {
		n += snprintf(str + n, sizeof(str) - n, "%s", "#");
	}
	
	for(size_t i = 0; i < frame->payload_len; i++){
		n += snprintf(str + n, sizeof(str) - n, "%02X", frame->payload[i]);
	}
	
	printf("%s\n", str); 
	system(str);
}

/* First node of frame linked list. */
static CAN_frame *top = NULL;

/* Serach frame name to use it as alias for simulations. 
 * Check for initial name, if next is null, return NULL. 
 * Loop for all names, if found return frame with name matched.
 * If not found return NULL. */
CAN_frame *findFrame(char *name){
	CAN_frame *walker = top;
	if(walker == NULL){
		return NULL;
	}

	while(walker != NULL){
		if(strcmp(name, walker->name) == 0){
			return walker;
		} else { 
			walker = walker->next;
		}
	}
	return NULL;
}


/* Append new frame names to the frame linekd list
 * Header for CAN frame's am linked list.  */
void appendFrame(CAN_frame *frame){
	if(top == NULL) {
		top = frame;
		return;
	}

	CAN_frame *walker = top;
	while(walker->next != NULL){
		walker = walker->next;
	} 
	walker->next = frame;
	return;
}

/* ======================== EXECUTION STRUCTURES ====================================== */

/* These fucntions anre meant to translate teh string given in the command 
 * line as variables thata re requested by the object allocators fucntions. 
 * They check is the arguments are valid for the specific command.
 *
 * If the values get make sense or are valid are handled by the allocators 
 * functions themself. */
 
int wrapCreateFrame(int argc, char **argv){
	/* frame <name> <id> <length_bytes> [is_fd] 
	 *
	 * Initially the format of each input is check.
	 * Then the semantic meaning is checked as well. */
	 
	/* Argument number check. */
	int min_arg = 4; 
	int max_arg = min_arg + 1;
	if(argc < min_arg) {
		fprintf(stderr, "Error: Missing %d argument(s). \n", min_arg-argc);
		return 1;
	}
	if(argc > max_arg) {
		fprintf(stderr, "Exceeding arguments: %d intead of  %d max.\n", argc, min_arg+1);
		return 1;
	}
	bool fd = false;
	if (argc == max_arg) fd = true;

	/* Check fd spelling. */
	if(fd && strcmp(argv[4], "fd") != 0) {
		fprintf(stderr,"Error: 5th argument misspelled: %s intead of 'fd'\n", argv[4]);
		return 2;
	}
		
	/* Can ID conversion from string to actual number. 
	 * can_id in HEX if with 0x otherwise considered as decimal. */
	char *end;
	unsigned long int can_id = strtoul(argv[2], &end, 0);
	if(*end != '\0') {
		fprintf(stderr, "Error: can_id not a number. \n");
		return 3;
	}
	if(argv[2][0] == '-') {
		fprintf(stderr, "Error: negative Can ID.\n");
		return 3;
	}
	if(can_id > UINT32_MAX) {
		fprintf(stderr, "Error: can_id exceeds maximum allowed.	\n");
		return 3;
	}
	
<<<<<<< HEAD
	/* Lenght conversion. 
	 * String to unsigned long (strtoul) converts every cifre to its numerical value.
	 * This is iterated till a non-cifre is reached. 
	 * When this occur, the position reached is saved into an address.
	 * If inside the address the character saved is '\0', this means that the conversion
	 * continued until the end of the strng, meaning there were no non-covnertible chars.
	 *
	 * Example: 0x4Z1, stored as:
	 * [1000] = '4', [1001] = 'Z', [1002] = '1', [1003] = '\0'.
	 * 
	 * char *end -> just a random address 
	 * [5000] = [garbage]
	 *
	 * While strtoul process each char:
	 * 4 -> convertible 
	 * Z -> not convertible -> it stops and save the address where it stopped.
	 * 
	 * [5000] = [1001]
	 *
	 * Therefore: 
	 * end contains the address where the first not convertible char is stored.
	 * &end whihc is the data inside the address of end is the first not convertible char.
	 *
	 * Asking for &end == '\0' means "strtoul ended correctly? It converted the full string?" 
	 */
=======
	/* Lenght conversion. */
>>>>>>> 24d415eb59bb04811336ba1da27fccd8294460ba
	unsigned long int len = strtoul(argv[3], &end, 0);
	if(*end != '\0'){
		fprintf(stderr, "Error: frame lenght not a number.\n");
		return 4;
	}
	if(argv[3][0] == '-') {
		fprintf(stderr, "Error: negative frame length.\n");
		return 4;
	}

	/* Check for frame name duplicate. */
	if(findFrame(argv[1]) != NULL) {
		fprintf(stderr, "Error: frame name already declared. \n");
		return 5;
	}

	/* Create frame and append */
	CAN_frame *newborn = createCanFrameObj(argv[1], can_id, len, fd);
	if(newborn == NULL) {
		return 6;
	} 
	appendFrame(newborn);

	/* [DEBUG]: print what has been understood. */
	printf("Name: %s\n", argv[1]);
	printf("Can id: %lu\n", can_id);
	printf("Lenght: %zu\n", len);
	printf("Is fd?: %d\n", fd);
	return 0;
}

int wrapDefSig(int argc, char **argv){
	return 0;
}
int wrapSetSig(int argc, char **argv){
	return 0;
}
int wrapSendFrame(int argc, char **argv){
	return 0;
}

/* Structure that hanldes the comands executed by the terminal.
 * There will be the name of the command, defined in the tbale.
 * Then there is the function that actually executes the commnd.
 * 
 * Note that the execution function is a generic address.
 * Basically is an address of where the execution funciton is stored
 * and that accepts two arguments: number of arguments and its strings.*/
typedef struct cmd {
	const char *name;
	int (*run)(int argc, char **argv);
} cmd;

/* Structure where all the comamnds accepted by the interpreter are sved.
 * Here for each word the execution pahse is linked.
 * New commands can be added here and the code will update by itself. */
struct cmd table[] = {
	{ "frame", wrapCreateFrame },
	{ "def",   wrapDefSig },
	{ "set",   wrapSetSig },
	{ "send",  wrapSendFrame }
	// TO DO: send cyc 
};

/* ============================ example =============================== */
void runExample(){
	/* data declaration */
	int frame_bytes = 3;

	int sig1_start = 0;
	int sig1_len = 8;

	int sig2_start = 8;
	int sig2_len = 8;

	int sig3_start = 16;
	int sig3_len = 8;

	/* Creation and use of CAN objects. */
	CAN_frame *trial = createCanFrameObj("trial",0x101 ,frame_bytes, false);

	CAN_signal *sig1 = defSignal(trial, "prove", sig1_start, sig1_len, true);
	uint8_t vals1[] = {0x56};
	setSignal(trial, sig1, vals1);

	CAN_signal *sig2 = defSignal(trial, "prove2", sig2_start, sig2_len, true);
        uint8_t vals2[] = {0xAA};
        setSignal(trial, sig2, vals2);

        CAN_signal *sig3 = defSignal(trial, "prove3", sig3_start, sig3_len, true);
        uint8_t vals3[] = {0xFF};
        setSignal(trial, sig3, vals3);

	CAN_signal *walker = trial->head;
	while(walker != NULL) {
		printf("%s\n",walker->name);
		walker = walker->next;
	}

	printf("%02X\n%02X\n%02X\n", trial->payload[0], trial->payload[1], trial->payload[2]);

	sendCanFrame(trial, "vcan0");

	releaseCanFrame(trial);

}

/* ============================ MAIN ================================== */
int main () {
	char line[MAX_LINE_LEN];
	char *words[MAX_WORDS];
	size_t num_cmds = sizeof(table)/sizeof(table[0]);

	/* EVALUATE POSSIBLE ANIMATION 
	printf("starting arrow: (-|--> \n");
	sleep(1); 
	printf("starting arrow: -|)--> \n");
	sleep(1);
	printf("starting arrow: |) ---> \n");
	sleep(1);
	fflush(stdout);	
	*/

	/* Using a sctructure always true and then:
	 * - printing + fflush
	 * - read line 
	 * - process it
	 * Guarantuees that the printing is always fomratted correclty. */
	while(1) {			

		printf("arrow> ");
		fflush(stdout);
	
		if(fgets(line, MAX_LINE_LEN, stdin) == NULL){
			printf("\n");
			break;
		}
		
		int num_words = 0;
		bool too_long = false;
		for(char *w = strtok(line, " \t\n"); w != NULL; w = strtok(NULL," \t\n")){
			if(num_words < MAX_WORDS) {
				words[num_words] = w;
				num_words++;		
			} else {
				fprintf(stderr, "Error: line reached maximum of %d words.\n", 
				MAX_WORDS);
				too_long = true;
				break;
			}
		}
		/* Check case for no words -> restart from command line inputs. 
		 * Otherwise we would check words[0] which point to nothing. 
		 * Therefore we have to avoid reference to unallocated memory.
		 * 
		 * Quit before too long so to give it priority over max word message. */
		if(num_words == 0) continue;  
		if(strcmp(words[0],"quit") == 0){
			printf("arrow> quitting...\n");
			break;
		}
		if(too_long) continue;

		 bool cmd_found = false;
		 /* Check for commands and run them. */
		 for(size_t i = 0; i < num_cmds; i++){
		 	if(strcmp(words[0], table[i].name) == 0){
				table[i].run(num_words, words);
				cmd_found = true;
				break;
		 	}
		 }
		 if(!cmd_found) {
			fprintf(stderr, "Error: command not recognised.\n");
		 }
	}
	return 0;
}
