/*
Plugin to mask some values when measuring grub config command lines. 
Replace the default verification function 


*/

#include <regex.h>

#include <grub/misc.h>
#include <grub/verify.h>
/* also includes grub/list.h*/

#include <grub/tpm.h>
#include <grub/command.h>
#include <grub/extcmd.h>


#define MAXMASKLEN 200
#define INCLUDE_TESTCMD 1
#define MAXMATCHES 8



/* mandatory*/

GRUB_MOD_LICENSE("GPLv3+");

char modname[] __attribute__((section(".modname"))) = "maskedtpm";

char moddeps[] __attribute__((section(".moddeps"))) = "";

static grub_extcmd_t mask_verify_cmd;
static char next_mask[MAXMASKLEN + 1];

/* we have to replace the original tpm verifier, but still need it*/

static struct grub_file_verifier *original_tpm_verifier = NULL;

static bool tpm_verifier_not_found = 0;

static unsigned int count_mask_applications;

const char  tpmstring[] = "tpm\0"; /* needs to match: used to name tpm verifier in tpm.c */




// forward declarations of functions defined by the verify API
static grub_err_t
grub_masked_verify_init (grub_file_t io,
		      enum grub_file_type type,
		      void **context, enum grub_verify_flags *flags);

static grub_err_t
grub_masked_verify_string (char *str, enum grub_verify_string_type type);

static grub_err_t
grub_masked_verify_write (void *context, void *buf, grub_size_t size);


static struct grub_file_verifier grub_masked_verifier = {
  .name = "masked_tpm",
  .init = grub_masked_verify_init,
  .write = grub_masked_verify_write,
  .verify_string = grub_masked_verify_string,
};


static grub_err_t
grub_masked_verify_init (grub_file_t io,
		      enum grub_file_type type,
		      void **context, enum grub_verify_flags *flags)
{

  if (original_tpm_verifier)
  {
    return original_tpm_verifier->init(io,type,context,flags);
  }
  else
  {
    *flags |= GRUB_VERIFY_FLAGS_SKIP_VERIFICATION;
  }

   return GRUB_ERR_NONE;
}

int try_find_unregister_tpm_verifier(void);

/*
This function is essential "trick" to allow the mask mechanism as a grub2 plugin.
It searches the list of verifiers and removes the default tpm-verifier but 
keeps a reference. 
Furthermore the masked verifier registers instead.
All verifier invocations are handed to the original verifier.
Only for command string verification the masking mechanism is applied, if a mask command is invoked before.
At termination the original verifier is re-registered.

*/

int try_find_unregister_tpm_verifier(void)
{
  struct grub_file_verifier *grub_file_verier_list_el ;
  if (original_tpm_verifier)
       return 1;
  FOR_LIST_ELEMENTS(grub_file_verier_list_el,grub_file_verifiers)
       {
          if (0 == grub_strcmp(tpmstring,grub_file_verier_list_el->name))
            {
              original_tpm_verifier = grub_file_verier_list_el;
              grub_dprintf("maskverify","Found original TPM verifier");
            }
       }
  if (original_tpm_verifier)
  {
    grub_verifier_unregister(original_tpm_verifier);
    grub_verifier_register (&grub_masked_verifier);
  }
  else
  {
    tpm_verifier_not_found  = 1; /* do not repeat search, all operations are  noop */
    return 0;
  }
  return 1;
}



static grub_err_t
grub_masked_verify_string (char *str, enum grub_verify_string_type type)
{
  int rexres;
  int strlen;
  char *masked_string;
  int i;
  unsigned int lastmatch; // last match will be used for masking
  regex_t  preg;
  regmatch_t pmatch[MAXMATCHES];
  if ('\0' != next_mask[0])
     {
       rexres = regcomp(&preg,next_mask,REG_NEWLINE | REG_EXTENDED);
       next_mask[0] = '\0'; /* reset mask after first use */
       if (rexres)
          {
            grub_dprintf ("maskverify","Masking Verfier failed: %d\n", rexres);
               
          }else{
            rexres = regexec(&preg,str,8,pmatch,0);
            grub_dprintf ("maskverify","regexec result %d - pmatch 1 %d -  %d\n",rexres,pmatch[0].rm_so,pmatch[0].rm_eo);
            if ((0 == rexres)  && (0 <= pmatch[0].rm_so))
               {
                strlen = grub_strlen (str);
                masked_string = grub_malloc(strlen);
                lastmatch = 0;
                for (i=1;i<MAXMATCHES;i++)
                   if   (-1 == pmatch[i].rm_so)
                     {
                     lastmatch  = i-1;
                     break;
                     }
                if (!masked_string)
                   return grub_errno;
                grub_memcpy (masked_string,str,strlen);
                for (i=pmatch[1].rm_so;i<pmatch[lastmatch].rm_eo;i++)
                  masked_string[i] = ' '; 
                grub_dprintf ("maskverify","Masked string: %s\n",masked_string);
                if (original_tpm_verifier)
                  return original_tpm_verifier -> verify_string (masked_string,type);
               }
          }
      }
  if (original_tpm_verifier)
          return original_tpm_verifier -> verify_string (str,type);
  return GRUB_ERR_NONE;
}

static grub_err_t
grub_masked_verify_write (void *context, void *buf, grub_size_t size)
{
  
  if (original_tpm_verifier)
  {
    return original_tpm_verifier->write(context,buf,size);
  }else
  return GRUB_ERR_NONE;

}


static grub_err_t grub_ext_cmd_maskverify (grub_extcmd_context_t ctxt  __attribute__ ((unused)), int argc, char **argv)
{
  if (argc <= 0)
     {
      try_find_unregister_tpm_verifier();
      next_mask[0] = '\0';
      return GRUB_ERR_NONE;
     }
   if (1 == argc )
      {   
       grub_strncpy(next_mask,argv[0],MAXMASKLEN);
       grub_dprintf("maskverify","copied mask  %s",next_mask);
       /* not externallz visible 
        grub_tpm_verify_string(next_mask,GRUB_VERIFY_COMMAND); */
       return GRUB_ERR_NONE;
      }
  return GRUB_ERR_BAD_ARGUMENT;  
}

#ifdef INCLUDE_TESTCMD
static grub_err_t grub_ext_cmd_maskverifytest (grub_extcmd_context_t ctxt  __attribute__ ((unused)), int argc __attribute__ ((unused)), char **argv __attribute__ ((unused)))
{
  struct grub_file_verifier *grub_file_verier_list_el ;
  grub_printf_("maskverifytest called Version 26111414\n");
  grub_dprintf("maskverify","next mask    %s",next_mask);
  int grub_origverifier_found = (original_tpm_verifier != NULL);
  grub_dprintf("maskverify","orig verifier found  %c",grub_origverifier_found? 'Y':'N');
  grub_printf("Verifierlist:\n"); 
  FOR_LIST_ELEMENTS(grub_file_verier_list_el,grub_file_verifiers)
       {      
              grub_printf("Entry:  %s",grub_file_verier_list_el->name);
        }
  return GRUB_ERR_NONE;
}


#endif

static const struct grub_arg_option options[] = {
  {
    .longarg  = "param",              /* --param */
    .shortarg = 'p',                  /* -p */
    .flags    =  1, /* GRUB_ARG_OPTION_ARGUMENT,  Requires a string value */
    .doc      = "Specify the string value", 
    .type     = ARG_TYPE_STRING       /* Target data type */
  },
  {0, 0, 0, 0, 0, 0}                  /* Array sentinel */
};





GRUB_MOD_INIT(maskverify)
{
  mask_verify_cmd = grub_register_extcmd ("maskverify",grub_ext_cmd_maskverify,0,N_("MASK-REGEX"),
                                        N_("Provide a regular expression that will be matched on the next command, and mask for PCR measurement"),
                                        options);
  #ifdef INCLUDE_TESTCMD
  mask_verify_cmd = grub_register_extcmd ("maskverifytest",grub_ext_cmd_maskverifytest,0,N_(""),
                                          N_("Test Mask Feature"),
                                        options);                             
  #endif                                      
  original_tpm_verifier=NULL;
  tpm_verifier_not_found = 0;
  count_mask_applications = 0;
}

                                        
GRUB_MOD_FINI(maskverify)
{
    grub_unregister_extcmd( mask_verify_cmd);
    if (original_tpm_verifier)
       {
         grub_verifier_register (original_tpm_verifier);
         original_tpm_verifier = NULL;
       }
}