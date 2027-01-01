"""One-shot JSON integration for the existing owner's Build Assistant.
Only documented fixed operations are dispatched; no shell or remote tool."""
import argparse,json,os,sys
from pathlib import Path
from mtb5 import Assistant
def main():
    cli=argparse.ArgumentParser()
    cli.add_argument("operation",choices=("start","build","test","fix","status","math","learn","github-status","github-fetch"))
    cli.add_argument("argument",nargs="?",default="")
    cli.add_argument("--knowledge",type=Path,default=Path(os.environ.get("MTB_DATA",Path.home()/"MTBStudioX"/"AI_Knowledge")))
    args=cli.parse_args()
    command={"start":"/build-start","build":"/build","test":"/test","fix":"/fix","status":"/build-status","math":"/math-calc","learn":"/learn-this","github-status":"/github-status","github-fetch":"/github-fetch"}[args.operation]
    bot=Assistant(args.knowledge)
    try:
        r=bot.ask(command+(" "+args.argument if args.argument else ""))
        print(json.dumps(r,ensure_ascii=True),flush=True)
        return 0 if r["ok"] else 2
    except (ValueError,OSError,RuntimeError) as e:
        print(json.dumps(dict(ok=False,text=str(e)[:300])),flush=True);return 2
    finally:bot.close()
if __name__=="__main__":raise SystemExit(main())
