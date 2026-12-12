from pathlib import Path
import sys
root=Path(sys.argv[1]); dest=root/'nst-install/include';dest.mkdir(parents=True,exist_ok=True)
config='\n'.join(' '.join([parts[0], 'OPENBLAS_'+parts[1], *parts[2:]]) for line in (root/'config_last.h').read_text().splitlines() if (parts:=line.split()))
(dest/'openblas_config.h').write_text('#ifndef OPENBLAS_CONFIG_H\n#define OPENBLAS_CONFIG_H\n'+config+'\n#define OPENBLAS_VERSION "OpenBLAS 0.3.33"\n'+(root/'openblas_config_template.h').read_text()+'\n#endif\n')
(dest/'cblas.h').write_text((root/'cblas.h').read_text().replace('common','openblas_config'))
