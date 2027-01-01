"""Explicit, text-only provider adapters. No tools, URLs supplied by users,
filesystem access, automatic upload, retries, downloads, or learning."""
import http.client,json,os,re,ssl
from h32_modes import MAX_PROMPT,unique

# Model identifiers deliberately supplied by the owner, rather than guessing
# availability or downloading models. Only these official HTTPS destinations.
SPECS={
    "openai":("api.openai.com","/v1/chat/completions","OPENAI_API_KEY","MTB_OPENAI_MODEL"),
    "claude":("api.anthropic.com","/v1/messages","ANTHROPIC_API_KEY","MTB_CLAUDE_MODEL"),
    "gemini":("generativelanguage.googleapis.com","/v1beta/openai/chat/completions","GEMINI_API_KEY","MTB_GEMINI_MODEL"),
    "deepseek":("api.deepseek.com","/chat/completions","DEEPSEEK_API_KEY","MTB_DEEPSEEK_MODEL"),
}
MODEL=re.compile(r"[A-Za-z0-9][A-Za-z0-9_.:-]{0,127}\Z")
MAX_HTTP=262144
class RemoteError(RuntimeError):pass

def config(provider):
    if provider not in SPECS:return None
    host,path,keyvar,modelvar=SPECS[provider]
    model=os.environ.get(modelvar,"")
    key=os.environ.get(keyvar,"")
    if not MODEL.fullmatch(model) or not 1<=len(key)<=4096 or not all(33<=ord(x)<=126 for x in key):return None
    return host,path,key,model

def available(provider):
    return config(provider) is not None

def transport(host,path,headers,body):
    # Certificate/hostname checks enabled, redirects not followed.
    c=http.client.HTTPSConnection(host,443,timeout=45,context=ssl.create_default_context())
    try:
        c.request("POST",path,body=json.dumps(body,ensure_ascii=True).encode("utf8"),headers=headers)
        r=c.getresponse()
        if r.status!=200:raise RemoteError("Provider returned a non-success status")
        data=r.read(MAX_HTTP+1)
        if len(data)>MAX_HTTP:raise RemoteError("Provider response exceeds size limit")
        return json.loads(data,object_pairs_hook=unique)
    finally:c.close()

def request(provider,prompt,send_prompt=False,*,post=transport):
    if send_prompt is not True:raise ValueError("Explicit prompt-only sharing consent required")
    if not isinstance(prompt,str) or not prompt.strip() or len(prompt.encode("utf8"))>MAX_PROMPT:raise ValueError("Prompt exceeds limit")
    cfg=config(provider)
    if not cfg:raise RemoteError("Provider not configured")
    host,path,key,model=cfg
    headers={"Content-Type":"application/json","Accept":"application/json"}
    body={"model":model,"messages":[{"role":"user","content":prompt}]}
    if provider=="claude":
        headers.update({"x-api-key":key,"anthropic-version":"2023-06-01"})
        body["max_tokens"]=1024
    else:
        headers["Authorization"]="Bearer "+key
        body["stream"]=False
        body["max_completion_tokens" if provider=="openai" else "max_tokens"]=1024
        if provider=="openai":body["store"]=False
    data=post(host,path,headers,body)
    if not isinstance(data,dict):raise RemoteError("Unexpected provider response")
    if provider=="claude":
        if data.get("stop_reason") not in ("end_turn","stop_sequence") or not isinstance(data.get("content"),list):raise RemoteError("Incomplete or unsupported Claude result")
        blocks=data["content"]
        if not blocks or any(not isinstance(b,dict) or b.get("type")!="text" or not isinstance(b.get("text"),str) for b in blocks):raise RemoteError("Plain text only")
        value="\n".join(b["text"] for b in blocks)
    else:
        choices=data.get("choices")
        if not isinstance(choices,list) or len(choices)!=1 or not isinstance(choices[0],dict) or choices[0].get("finish_reason")!="stop":raise RemoteError("Incomplete provider result")
        msg=choices[0].get("message")
        if not isinstance(msg,dict) or msg.get("tool_calls") or msg.get("function_call") or msg.get("refusal"):raise RemoteError("Plain text only")
        value=msg.get("content")
    if not isinstance(value,str) or not value.strip() or len(value.encode("utf8"))>MAX_HTTP:raise RemoteError("Invalid provider text")
    return value
