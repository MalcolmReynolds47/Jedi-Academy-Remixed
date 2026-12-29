"""Exercise the application through real mouse input on a private, silent test desktop."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import secrets
import shutil
import threading
import time

import jar_test_desktop as isolation
from mp_listen_context_players import ContextWindow, VK_ESCAPE, WM_CHAR
from mp_local_lab import laboratory, open_ports, server_status
from mp_listen_pause import tap, close_private_window

SCRIPTS = Path(isolation.__file__).resolve().parent

MODES=[('ffa',0),('duel',3),('powerduel',4),('team',6),('siege',7),('ctf',8)]


class Control:
    def __init__(self, lab, report, name='Pilot', *, network=False, home=None, settings=(), renderer=None):
        isolation.require_private_desktop()
        self.lab=lab
        self.report=report
        self.name=name
        renderer=renderer or report.get('renderer','rdjar-mp-vanilla')
        self.size=tuple(map(int,report.get('size','800x600').split('x')))
        custom={} if self.size==(800,600) else dict(r_mode=-1,r_customwidth=self.size[0],r_customheight=self.size[1])
        self.log=[]
        self.results=lab.results
        self.report['clients'][name]=self.log
        config = ('set developer 1','set con_notifytime 0','set cg_draw2D 1',f"set ui_jarCampaignParty {report['party']}",
                  f'set ui_jarCampaignPort {lab.port}','set ui_jarCampaignPlayers 2',
                  'set ui_jarSoloMap mp/ffa3','set ui_jarSoloSave 0','set ui_jarHostMap mp/ffa3',
                  'set sv_master1 ""','set sv_master2 ""','set sv_master3 ""','set sv_master4 ""','set sv_master5 ""',
                  'set ui_joinGametype 2',*settings,
                  'set test_step "execq step1.cfg"',
                  'set shell_poll "vstr test_step; wait 5; vstr shell_continue"',
                  'set shell_continue "vstr shell_poll"',
                  'echo LISTEN_TEST_ENTRY','vstr shell_poll')
        self.p = p = lab.suite['Player'](name,lab.mod,home or lab.game/name,self.results,
                                      lab.port if name=='Pilot' else lab.suite['free_port'](),'\n'.join(config),
                                      startup={'in_nograb':1,'net_enabled':int(network),'cl_motd':0,'cl_allowDownload':0,
                                               'sv_master1':'','sv_master2':'','sv_master3':'','sv_master4':'','sv_master5':'',**custom},
                                      renderer=renderer,poll_commands=False)
        self.report['pids'].append(p.process.pid)
        self.w=None
        lab.stack.callback(self.close)
        p.wait('LISTEN_TEST_ENTRY',60)
        p.do('wait 8')
        self.w=ContextWindow(p,sync_mouse=True)
        p.wait('SDL audio driver is "dummy"',10)
        drivers=re.findall(r'Trying to load "(rdjar-mp-[a-z0-9]+)_x86_64\.dll"',p.text())
        assert drivers and set(drivers)=={renderer}, (renderer,drivers)
        self.report.setdefault('loaded',{})[name]=drivers

    def close(self):
        if getattr(self,'closed',False):
            return
        if self.p.process.poll() is None:
            close_private_window(self.p,self.w or ContextWindow(self.p))
        self.p.close()
        assert self.p.process.returncode==0
        drivers = re.findall(r'SDL audio driver is "([^"]+)"',self.p.text())
        assert drivers and set(drivers)=={'dummy'}, drivers
        self.report['drivers'][self.name]=drivers
        self.closed=True

    def capture(self,label,action='start'):
        self.p.screenshot(label)
        shot=self.p.profile/'screenshots'/(label+'.png')
        dest=self.results/(self.p.name+'-'+label+'.png')
        shutil.copyfile(shot,dest)
        from PIL import Image
        with Image.open(dest) as frame:
            assert frame.size==self.size, (label,frame.size,self.size)
        print(self.p.name,label,action,flush=True)
        self.log.append(dict(page=label,action=action))
        return dest

    def verify_titles(self,expected,right=.74):
        from PIL import Image, ImageChops
        def title(label):
            with Image.open(self.results/f'{self.name}-{label}.png') as shot:
                w,h=self.size
                return shot.crop((round(.045*w),round(32*h/600),round(right*w),round(85*h/600))).convert('RGB')
        for label,returns in expected.items():
            base=title(label)
            for other in returns:
                diff=ImageChops.difference(base,title(other)).convert('L')
                assert sum(diff.histogram()[24:])<20, (label,other)
        self.log.append(dict(verified_returns=expected))

    def click(self,label,x,y):
        self.w.click(x,y)
        return self.capture(label,[x,y])

    def verify_help(self,bounds,distinct,same=()):
        """Compare the rendered help strip, excluding buttons and the pointer."""
        from PIL import Image
        def line(label):
            with Image.open(self.results/f'{self.name}-{label}.png') as shot:
                rect=tuple(round(n*scale) for n,scale in zip(bounds,(shot.width/640,shot.height/480)*2))
                return hashlib.sha256(shot.crop(rect).tobytes()).digest()
        assert len({line(name) for name in distinct})==len(distinct),distinct
        for left,right in same:
            assert line(left)==line(right),(left,right)
        self.log.append(dict(distinct_help=distinct,matching_help=same))

    def esc(self,label):
        tap(self.w,VK_ESCAPE)
        return self.capture(label,'Escape')

    def inspect(self,*cvars):
        offset=len(self.p.text())
        self.p.do(*cvars)
        return dict(re.findall(r'Cvar (\w+) = "([^"]*)"',re.sub(r'\^[0-9]','',self.p.text()[offset:])))

    def check(self,**expect):
        got=self.inspect(*expect)
        print('Cvars',got,flush=True)
        for key,value in expect.items():
            assert str(value)==got.get(key), (key,value,got)
        self.log[-1].setdefault('values',{}).update(got)

    def live_click(self,x,y):
        # With the CFG loop drained, leave time between relative motions so a
        # busy renderer does not combine the corner anchors into one delta.
        from mp_listen_context_players import WM_MOUSEMOVE
        self.w.focus()
        for ax,ay in ((2,2),(795,595),(1,1),(x+1,y+1)):
            self.w.post(WM_MOUSEMOVE,0,ax | (ay << 16))
            time.sleep(.2)
        self.w.press_mouse(x,y)
        self.log.append(dict(action=[x,y]))

    def live_shot(self,label):
        # The command buffer is free to run appended server commands and
        # the menu's own screenshot handler after the polling loop exits.
        # F12 filenames have one-second resolution. Two fast clicks must
        # not compete for the same filename on a faster renderer.
        wait = getattr(self,'next_shot',0) - time.monotonic()
        if wait > 0:
            time.sleep(wait)
        shots=self.p.profile/'screenshots'
        before=set(shots.glob('*'))
        tap(self.w,0x7b)
        from PIL import Image
        until=time.monotonic()+5
        while time.monotonic()<until:
            for shot in set(shots.glob('*'))-before:
                try:
                    with Image.open(shot) as im:
                        im.load()
                except OSError:
                    continue
                target=self.results/(self.name+'-'+label+shot.suffix)
                shutil.copyfile(shot,target)
                self.next_shot=time.monotonic()+1.05
                self.log.append(dict(page=label,action='menu screenshot'))
                print(self.name,label,flush=True)
                return target
            time.sleep(.1)
        raise AssertionError(('Missing screenshot',self.name,label))

    def final_click(self,label,x,y,*,entry=True):
        # Release the CFG poller before the button appends a map or quit.
        self.w.point(x,y)
        if entry:
            (self.p.profile/'resume.cfg').write_text('set shell_continue "vstr shell_poll"\necho SHELL_MAP_ENTERED\nvstr shell_poll\n')
            self.p.do('set activeAction "execq resume.cfg;"')
        self.p.do('set shell_continue ""')
        time.sleep(.25)
        self.w.sync_mouse=False
        if label=='quit-confirmed':
            from mp_listen_context_players import WM_LBUTTONDOWN, WM_LBUTTONUP
            pos=(x+1)|((y+1)<<16)
            self.w.post(WM_LBUTTONDOWN,1,pos)
            self.w.post(WM_LBUTTONUP,0,pos)
        else:
            self.w.press_mouse(x,y)
        self.log.append(dict(page=label,action=[x,y]))
        print(self.name,'Activated',label,flush=True)
        if not entry:
            return
        self.p.wait('SHELL_MAP_ENTERED',45)
        self.w.sync_mouse=True
        self.p.do('wait 10','clientinfo')
        assert re.search(r'\bstate: 8\s*$',self.p.text(),re.M)
        self.capture(label+'-active','active')


def pages(lab,report):
    c=Control(lab,report)
    c.capture('main')
    c.click('campaign',134,174)
    c.click('empty-continue',134,263)
    c.verify_titles({'campaign':['empty-continue']})
    c.click('join',458,263)
    c.click('join-lan',142,158)
    c.check(ui_netSource=0,ui_joinGametype=0)
    c.esc('join-back')
    c.click('campaign-return',98,456)
    c.click('load',155,309)
    c.click('campaign-back',98,456)
    c.click('hostcoop',463,220)
    c.click('empty-host-continue',316,309)
    c.verify_titles({'hostcoop':['empty-host-continue']})
    c.click('campaign-afterhost',98,456)
    c.click('home',98,456)
    c.click('sandbox',143,234)
    c.click('solo',136,180)
    c.click('solo-back',113,458)
    c.click('host',140,237)
    c.click('host-back',113,458)
    c.click('manager',138,354)
    c.click('manager-back',113,458)
    c.click('sandbox-direct',459,292)
    c.click('sandbox-return',113,458)
    for name,source,y in [('lan',0,180),('internet',1,233),('favorites',6,351)]:
        c.click('sandbox-'+name,450,y)
        c.check(ui_netSource=source,ui_joinGametype=0)
        c.esc('sandbox-'+name+'-return')
    c.click('sandbox-home',113,458)
    c.click('multiplayer',162,298)
    for i,(mode,value) in enumerate(MODES):
        c.click(mode,133,173+i*42)
        c.check(ui_netGametype=i,ui_actualNetGametype=value,ui_mapIndex=0,jar_sandbox=1)
        c.esc(mode+'-back')
    c.click('practice',457,298)
    c.esc('practice-back')
    for name,source,y in [('lan',0,170),('internet',1,215),('favorites',6,455)]:
        c.click('mp-'+name,476,y)
        c.check(ui_netSource=source,ui_joinGametype=0)
        c.esc('mp-'+name+'-return')
    c.click('mp-direct',465,257)
    c.click('mp-return',112,456)
    c.click('mp-home',112,456)
    c.click('quit',496,456)
    c.click('quit-cancel',147,288)
    c.click('main-direct',128,350)
    c.esc('main-return')
    c.verify_titles({
        'main':['home','sandbox-home','mp-home','quit-cancel','main-return'],
        'join':['join-back'],
        'campaign':['campaign-return','campaign-back','campaign-afterhost'],
        'sandbox':['solo-back','host-back','manager-back','sandbox-return',
                   'sandbox-lan-return','sandbox-internet-return','sandbox-favorites-return'],
        'multiplayer':['mp-return','practice-back','mp-lan-return','mp-internet-return',
                       'mp-favorites-return',*(mode+'-back' for mode,_ in MODES)]
    })


def wait_status(lab,names,**values):
    end=time.monotonic()+15
    while time.monotonic()<end:
        fields,actual=server_status(lab.port)
        if sorted(names)==actual and all(fields.get(k)==str(v) for k,v in values.items()):
            return fields
        time.sleep(.35)
    raise AssertionError((names,actual,values,fields))


def duplicate_host(lab,report):
    """A running party must survive an accidental second host request."""
    isolation.require_private_desktop()
    settings=('set ui_jarHostPort 31070',)
    owner=Control(lab,report,network=True,home=lab.host,settings=settings)
    owner.click('campaign',129,174)
    owner.click('hostcoop',442,214)
    owner.final_click('start',135,309)
    mode=dict(jar_campaign=1,jar_sandbox=0,sv_maxclients=4)
    original=wait_status(lab,[owner.name],**mode)
    save=lab.host/'campaign'/('party-'+report['party'])/lab.mod.name/'campaign/slot-0.txt'
    deadline=time.monotonic()+15
    while time.monotonic()<deadline and not save.is_file():
        time.sleep(.25)
    assert save.is_file()
    owner.close()
    assert owner.p.profile.resolve() == (lab.host/lab.mod.name).resolve()
    assert (lab.game/'.jar-test-runtime').is_file() and lab.host.resolve().is_relative_to(lab.game.resolve())
    owner.p.profile.rename(lab.host/'first-client')
    wait_status(lab,[],**mode)
    fresh=Control(lab,report,'Return',network=True,home=lab.host,settings=settings)
    fresh.click('campaign',129,174)
    fresh.click('hostcoop',442,214)
    fresh.check(ui_jarManagerPort=0,ui_jarCampaignPort=lab.port,ui_jarCampaignSlot0=save.read_text().strip())
    (fresh.p.profile/'resume.cfg').write_text('set shell_continue "vstr shell_poll"\necho SHELL_MAP_ENTERED\nvstr shell_poll\n')
    fresh.p.do('set activeAction "execq resume.cfg;"')
    fresh.final_click('repeat-continue',312,309,entry=False)
    fresh.p.wait('JA:R host: A local server uses this port. Open Server options to rejoin.',15)
    wait_status(lab,[],**mode)
    fresh.live_shot('repeat-status')
    fresh.live_click(512,456)
    fresh.live_shot('options')
    fresh.live_click(493,180)
    fresh.p.wait('JA:R host: Server ready.',35)
    # A server can list a connecting client before its first playable frame.
    fresh.p.wait('SHELL_MAP_ENTERED',75)
    fresh.w.sync_mouse=True
    fresh.p.do('wait 10','clientinfo')
    assert re.search(r'\bstate: 8\s*$',fresh.p.text(),re.M)
    current=wait_status(lab,[fresh.name],**mode)
    assert current['mapname']==original['mapname']
    fresh.capture('reattached')
    fresh.check(ui_jarManagerPort=lab.port)
    fresh.esc('pause')
    fresh.click('manager',315,456)
    fresh.click('confirmed',490,290)
    fresh.final_click('stop',490,290,entry=False)
    fresh.p.wait('JA:R host: Server stopped.',25)
    assert server_status(lab.port)==({},[])
    print('Empty party, duplicate Continue, graphical rejoin and confirmed stop passed',flush=True)


def recovery(lab, report, hosted_campaign):
    """Reconnect to the existing local server with a different client process."""
    isolation.require_private_desktop()
    other = 31070 if lab.port != 31070 else 31071
    ports = {'ui_jarCampaignPort': lab.port if hosted_campaign else other,
             'ui_jarHostPort': other if hosted_campaign else lab.port}
    settings = tuple(f'set {name} {value}' for name,value in ports.items())
    owner = Control(lab,report,network=True,home=lab.host,settings=settings)
    if hosted_campaign:
        owner.click('campaign',129,174)
        owner.click('hostcoop',442,214)
        owner.final_click('start',135,309)
        mode = dict(jar_campaign=1,jar_sandbox=0,sv_maxclients=4)
    else:
        owner.click('sandbox',131,233)
        owner.click('setup',126,233)
        owner.final_click('launch',520,453)
        mode = dict(jar_sandbox=1,mapname='mp/ffa3')
    original = wait_status(lab,[owner.name],**mode)
    guest = direct_join(lab,report,'Guest','campaign' if hosted_campaign else 'sandbox')
    wait_status(lab,[owner.name,guest.name],**mode)
    session = original.get('jar_worldSession')
    owner.close()
    assert owner.p.profile.resolve() == (lab.host/lab.mod.name).resolve()
    assert (lab.game/'.jar-test-runtime').is_file() and lab.host.resolve().is_relative_to(lab.game.resolve())
    owner.p.profile.rename(lab.host/'first-client')
    wait_status(lab,[guest.name],**mode)
    print('Original client exited, guest still connected',flush=True)
    fresh = Control(lab,report,'Return',network=True,home=lab.host,settings=settings)
    fresh.click('landing',129,174 if hosted_campaign else 233)
    fresh.check(ui_jarManagerPort=0,**ports)
    x,y=(512,456) if hosted_campaign else (128,350)
    fresh.click('options',x,y)
    fresh.click('landing-back',90,456)
    fresh.verify_titles({'landing':['landing-back']})
    if hosted_campaign:
        fresh.click('hostcoop',442,214)
        fresh.click('host-options',x,y)
        fresh.esc('host-back')
        fresh.verify_titles({'hostcoop':['host-back'],'options':['host-options']})
    fresh.click('reattach',x,y)
    fresh.verify_titles({'options':['reattach']})
    fresh.final_click('rejoin',493,180)
    restored=wait_status(lab,[fresh.name,guest.name],**mode)
    assert restored['mapname']==original['mapname']
    if session:
        assert restored['jar_worldSession']==session
    fresh.check(ui_jarManagerPort=lab.port,**ports)
    print('Original map and guest retained after graphical rejoin',flush=True)
    guest.close()
    # A fresh Sandbox profile can receive retail's first-rank power setup.
    # Close this explicit server prompt before opening Pause.
    if not hosted_campaign and re.search(r' : nfr \d+ 1 \d+',fresh.p.text()):
        fresh.esc('rank-setup-closed')
    fresh.esc('pause')
    fresh.click('manager',315,456)
    fresh.click('confirmed',490,290)
    fresh.final_click('stop',490,290,entry=False)
    fresh.p.wait('JA:R host: Server stopped.',25)
    assert server_status(lab.port)==({},[])


def campaign_rejoin(lab,report):
    recovery(lab,report,True)


def sandbox_rejoin(lab,report):
    recovery(lab,report,False)


def close_campaign_client(lab,c,label):
    # A fresh client should see the server's party saves without the last
    # client's configuration. Only move a disposable test profile.
    c.close()
    profile=c.p.profile.resolve()
    target=(lab.host/('client-'+label)).resolve()
    assert (lab.game/'.jar-test-runtime').is_file()
    assert profile==(lab.game/'controller'/lab.mod.name).resolve()
    assert profile.is_relative_to(lab.game.resolve()) and target.is_relative_to(lab.game.resolve())
    assert not target.exists()
    profile.rename(target)


def leave_private_campaign(lab,c,saves,action):
    c.p.do('wait 40')
    c.capture('movie')
    c.esc('pause')
    c.click('disconnect',106,457)
    c.final_click('leave',463,241,entry=False)
    c.p.wait('JA:R host: Server stopped.',25)
    assert server_status(lab.port)==({},[])
    end=time.monotonic()+4
    while time.monotonic()<end and not (saves/'slot-0.txt').is_file():
        time.sleep(.1)
    print('Saved summaries',[(p.name,p.read_text().strip()) for p in saves.glob('slot-*.txt')],flush=True)
    close_campaign_client(lab,c,action)


def campaign(lab,report):
    saves=lab.host/'campaign'/('party-'+report['party'])/lab.mod.name/'campaign'
    for n,action in enumerate(('new','continue','load')):
        if n:
            # The journal determines whether the
            # party can continue. Damage only our disposable profile after exit.
            assert (lab.game/'.jar-test-runtime').is_file() and saves.resolve().is_relative_to(lab.game.resolve())
            summary=(saves/'slot-0.txt').read_text().strip()
            if action=='continue':
                (saves/'slot-0.txt').unlink()
            else:
                (saves/'slot-0.txt').write_text('kor2 34 4\n')
            (saves/'slot-8.txt').write_text('kor1 31 1\n')
        c=Control(lab,report,name='Pilot' if not n else action.title(),network=True,home=lab.host)
        c.click('campaign',129,174)
        if n:
            c.check(ui_jarCampaignSlot0=summary,ui_jarCampaignSlot8='')
            if action=='continue':
                assert not (saves/'slot-0.txt').exists()
            else:
                assert (saves/'slot-0.txt').read_text().strip()=='kor2 34 4'
        if action=='load':
            c.click('saves',113,310)
            c.click('automatic',121,129)
            c.final_click('load',491,452)
        else:
            c.final_click(action,134,220 if not n else 264)
        fields=wait_status(lab,[c.name],jar_campaign=1,jar_sandbox=0,sv_maxclients=1)
        assert fields['mapname']==(summary.split()[0] if n else 'yavin1'),fields
        c.log[-1]['map']=fields['mapname']
        leave_private_campaign(lab,c,saves,action)


def multiplayer(lab,report):
    unexpected=[]
    for i,(mode,value) in enumerate(MODES):
        c=Control(lab,report,name=mode,network=True,settings=('set jar_hostCheats 1','set ui_dedicated 2'))
        c.click('multiplayer',126,292)
        c.click('setup',121,173+i*42)
        c.check(ui_actualNetGametype=value,jar_sandbox=1,jar_hostCheats=1,ui_mapIndex=0)
        if not i:
            c.click('advanced',322,455)
            c.esc('setup-return')
        c.final_click('start',515,453)
        c.check(g_gametype=value,jar_sandbox=0,jar_hostCheats=0,ui_dedicated=0,dedicated=0)
        fields=c.inspect('mapname','jar_campaign','sv_cheats')
        print('Server',fields,flush=True)
        assert fields['mapname'] and fields.get('jar_campaign','0')=='0'
        c.log[-1]['values'].update(fields)
        if fields.get('sv_cheats')!='0':
            unexpected.append((mode,fields))
        c.close()
    assert not unexpected, ('Incorrect server cheat policy',unexpected)


def configuration(lab,report):
    c=Control(lab,report)
    c.capture('main')
    c.click('profile',438,175)
    c.click('profile-back',109,455)
    c.click('settings',433,232)
    c.click('settings-video',477,162)
    c.click('video-back',108,455)
    c.click('settings-back',108,455)
    c.click('standalone-controls',435,294)
    c.click('controls-back',110,455)
    c.click('standalone-video',432,350)
    c.esc('home')
    c.click('campaign',123,174)
    c.click('campaign-profile',433,305)
    c.click('saber',520,454)
    c.esc('saber-back')
    c.esc('campaign-profile-back')
    c.click('campaign-close',110,455)
    c.click('multiplayer',150,290)
    c.click('demos',435,344)
    c.esc('demos-back')
    c.click('rules',446,386)
    c.click('rules-back',115,455)
    c.click('mp-close',115,455)
    c.click('quit',495,455)
    c.verify_titles({'main':['profile-back','settings-back','controls-back','home','campaign-close','mp-close'],
                     'settings':['video-back'],'profile':['saber-back','campaign-profile'],
                     'campaign':['campaign-profile-back'],'multiplayer':['demos-back','rules-back']})
    c.final_click('quit-confirmed',451,286,entry=False)
    assert c.p.process.wait(timeout=15)==0


def direct_join(lab,report,name,kind):
    guest=Control(lab,report,name=name,network=True)
    guest.capture('title')
    if kind=='campaign':
        guest.click('campaign',128,174)
        guest.click('join',435,263)
        address_y=255
        join_y=305
    else:
        guest.click('play',135,232 if kind=='sandbox' else 292)
        guest.click('direct',468,292 if kind=='sandbox' else 252)
        address_y=169
        join_y=456
    guest.w.click(173,address_y)
    address=f'127.0.0.1:{lab.port}'
    for char in address:
        guest.w.post(WM_CHAR,ord(char),1)
    guest.w.cvar('ui_jarJoinAddress',address)
    tap(guest.w,0x0d)
    guest.capture('address')
    guest.final_click('connect',519,join_y)
    return guest


def choose_remix(c):
    # Exercise the real menu, including an abandoned preset, the empty
    # selection and the mixed-pool dependency. No settings console writes.
    c.click('preset-on',147,184)
    c.click('preset-off',147,184)
    c.click('custom',473,184)
    c.check(ui_jarRemixSeed=1)
    c.click('empty-selection',491,455)
    c.click('pool-alone',144,335)
    c.click('missing-category',491,455)
    c.click('cancel-remix',89,455)
    c.click('custom-again',472,184)
    c.click('world-all',513,376)
    c.click('per-event',479,144)
    c.w.click(187,143)
    # A clicked edit field starts at column zero. Type the full value as
    # the player would, without depending on an extended End key event.
    for ch in '16777217':
        c.w.post(WM_CHAR,ord(ch),1)
    c.w.cvar('ui_jarRemixSeed','16777217')
    tap(c.w,0x0d)
    c.capture('world-custom')
    for label,x in (('sound',249),('view',392),('movement',534)):
        c.click(label,x,88)
        c.click(label+'-all',523,378)
    c.click('ready',488,455)
    c.verify_titles({'hostcoop':['preset-on','preset-off','cancel-remix','ready'],
                     'custom':['empty-selection','missing-category','custom-again']})
    return '524287:16777217:1'


def view_randomizer(peer,previous,rules):
    from PIL import Image
    # All 19 selections in this fixture are on. Each should paint an
    # accent-colored value in the same place for owner and guest.
    shot=peer.click('party-randomizer',89,129)
    with Image.open(shot) as image:
        sx,sy=image.width/640,image.height/480
        rgb=image.convert('RGB')
        values=[]
        for x,y,rows in ((176,154,8),(376,154,5),(576,154,4),(576,298,2)):
            for row in range(rows):
                top=round((y+26*row)*sy)
                left=round(x*sx)
                cell=rgb.crop((left,top,left+round(31*sx),top+round(21*sy)))
                pixels=cell.get_flattened_data() if hasattr(cell,'get_flattened_data') else cell.getdata()
                count=sum(blue>145 and green>red+38 for red,green,blue in pixels)
                assert count>=6, (peer.name,x,y,row,count)
                values.append(count)
    assert len(values)==19
    peer.check(ui_jarRemixActive=rules)
    if peer.name=='Guest':
        peer.esc('back-from-randomizer')
    else:
        peer.click('back-from-randomizer',86,455)
    peer.verify_titles({previous:['back-from-randomizer']})
    return values


def remix(lab,report):
    coop(lab,report,custom=True)


def seed_edit(lab,report):
    """Exercise in-place correction, full-field replacement and direct Apply."""
    from mp_listen_context_players import WM_KEYDOWN, WM_KEYUP
    c=Control(lab,report)
    c.click('randomizer',357,456)
    c.esc('host')
    c.click('custom',473,184)
    c.click('weapons',141,209)

    def type_seed(value):
        for ch in value:
            c.w.post(WM_CHAR,ord(ch),1)
        c.p.do('wait 3')
        return c.inspect('ui_jarRemixSeed')['ui_jarRemixSeed']

    def extended(code):
        scan=(c.w.user32.MapVirtualKeyW(code,0)<<16)|(1<<24)
        c.w.post(WM_KEYDOWN,code,scan|1)
        c.w.post(WM_KEYUP,code,scan|0xc0000001)

    c.w.click(167,143)
    assert type_seed('12345')=='12345'
    extended(0x25)
    extended(0x25)
    assert type_seed('9')=='123945'
    c.capture('insert-digit')
    tap(c.w,0x0d)
    c.w.click(167,143)
    extended(0x27)  # Right before typing preserves the existing text.
    extended(0x2d)  # Insert toggles overstrike.
    assert type_seed('8')=='183945'
    c.capture('overwrite-digit')
    tap(c.w,0x0d)
    c.w.click(167,143)
    assert type_seed('10000000000')=='10000000000'
    tap(c.w,0x0d)
    c.click('seed-warning',490,455)
    c.w.click(167,143)
    assert type_seed('73')=='73'
    c.click('apply-once',490,455)
    c.verify_titles({'host':['apply-once']})
    c.click('reopen',473,184)
    c.check(ui_jarRemixSeed='73')
    c.close()


def navigation(lab,report):
    """Exercise keyboard focus away from the pointer and isolated user settings."""
    from mp_listen_context_players import WM_KEYDOWN, WM_KEYUP
    c=Control(lab,report,settings=('set jar_cameraPreset 0','set cg_fov 80'))
    def key(label,code,shift=False):
        c.w.focus()
        if shift:
            c.w.key(0x10,True)
        # Extended-key bit distinguishes cursor keys from the numeric pad.
        scan=c.w.user32.MapVirtualKeyW(code,0) << 16
        if code in (0x25,0x27):
            scan|=1<<24
        c.w.post(WM_KEYDOWN,code,scan|1)
        c.w.post(WM_KEYUP,code,scan|0xc0000001)
        if shift:
            c.w.key(0x10,False)
        c.p.do('wait 3')
        c.capture(label,('Shift+' if shift else '')+hex(code))

    c.capture('main')
    # Exercise both ends of resized buttons and the gap beside Direct connect.
    for name,x,y in (('campaign',287,175),('sandbox',272,235),('multiplayer',137,306),
                     ('direct',241,348),('gap',263,348),('settings',597,235),
                     ('controls',570,290),('video',441,350),('display',132,455),
                     ('interface',264,455),('randomizer',425,455),('quit',588,455)):
        c.w.point(x,y)
        c.capture('help-'+name)
    c.w.point(438,175)
    c.capture('hover')
    key('keyboard',0x09)
    key('camera',0x0d)
    c.check(ui_jarMP_jar_cameraPreset=0)
    c.w.point(574,88)
    key('preset',0x09)
    key('field',0x09)
    key('reverse',0x09,True)
    key('comfort',0x27)
    c.check(ui_jarMP_jar_cameraPreset=1,jar_cameraPreset=0)
    key('legacy',0x25)
    c.check(ui_jarMP_jar_cameraPreset=0)
    key('pending',0x0d)
    c.check(ui_jarMP_jar_cameraPreset=1)
    c.click('revert',277,455)
    c.check(ui_jarMP_jar_cameraPreset=0,jar_cameraPreset=0)
    c.click('change',155,141)
    c.click('apply',520,455)
    c.check(jar_cameraPreset=1)
    for n,page in enumerate(('console','interface','graphics','textures','detail','display','effects','combat'),1):
        c.click(page,62+n*64,88)
    c.esc('settings-home')
    c.click('randomizer',357,456)
    c.click('world',141,209)
    c.click('sound',254,87)
    c.esc('host')
    c.esc('campaign')
    c.click('saves',134,306)
    c.esc('campaign-return')
    c.esc('home')
    c.click('connect',133,349)
    c.click('address',191,170)
    c.w.post(WM_CHAR,ord('x'),1)
    c.w.cvar('ui_jarJoinAddress','x')
    c.capture('editing')
    c.w.click(191,219)
    for ch in '27961':
        c.w.post(WM_CHAR,ord(ch),1)
    c.w.cvar('ui_jarJoinPort','27961')
    tap(c.w,0x0d)
    c.esc('connect-home')
    c.verify_titles({'main':['settings-home','home','connect-home'],'campaign':['campaign-return']})
    c.verify_help((32,392,608,414),['main','hover']+['help-'+name for name in
                  ('campaign','sandbox','multiplayer','direct','settings','controls','video',
                   'display','interface','randomizer','quit')],
                  [('main','help-gap'),('keyboard','help-settings'),('home','help-multiplayer')])
    report['verified']=dict(keyboard=True,apply_and_revert=True,fields=True)
    c.close()


def live_rules(lab,report):
    """Use real menus on a default-off server with a read-only second seat."""
    host=Control(lab,report,network=True,home=lab.host)
    host.capture('main')
    host.click('main-display',82,455)
    host.esc('display-home')
    host.click('main-interface',224,455)
    host.esc('interface-home')
    host.click('main-randomizer',355,455)
    host.esc('main-host')
    host.esc('campaign')
    host.click('quick-randomizer',275,455)
    host.click('draft',140,208)
    host.esc('discard-to-host')
    host.verify_titles({'main':['display-home','interface-home'],'main-randomizer':['quick-randomizer'],
                        'main-host':['discard-to-host']})
    host.final_click('start',135,309)
    guest=direct_join(lab,report,'Guest','campaign')
    both=[host.name,guest.name]
    initial=wait_status(lab,both,jar_campaign=1,sv_maxclients=4)
    assert not initial.get('jar_remix')
    for c in (host,guest):
        c.w.cvar('ui_jarRemixTarget','0:0:0')
        c.w.cvar('ui_jarRemixEdit',str(int(c is host)))
        c.w.cvar('ui_jarRemixMovementMap','0')
        c.esc('pause-off')
    guest.click('rules-off',90,129)
    for name,x,y in (('edit',295,129),('settings',425,181),('interface',552,179),
                     ('video',431,288),('display',552,288),('idle',319,316)):
        host.w.point(x,y)
        host.capture('pause-help-'+name)
    host.click('pause-display',550,288)
    host.esc('display-return')
    host.click('pause-interface',550,180)
    host.esc('interface-return')
    serial=host.inspect('ui_jarMission')['ui_jarMission'].split()[0]
    offset=len(guest.p.text())
    guest.p.do(f'cmd jar_campaign_apply {serial} 31:123:0')
    guest.w.wait_text(offset,'Only the campaign host can do that.')
    host.p.do(f'cmd jar_campaign_apply {serial} 32:1:0')
    host.w.cvar('ui_jarRemixResult',serial+' 0')
    host.check(ui_jarRemixTarget='0:0:0')
    host.click('edit-off',295,129)
    host.click('world',143,208)
    for name,x,y in (('sound',250,88),('view',396,88),('move',530,88),('apply',521,455)):
        host.w.point(x,y)
        host.capture('editor-help-'+name)
    host.click('view',394,88)
    host.click('brightness',143,208)
    host.w.click(167,143)
    for ch in '16777217':
        host.w.post(WM_CHAR,ord(ch),1)
    host.w.cvar('ui_jarRemixSeed','16777217')
    tap(host.w,0x0d)
    target='8193:16777217:0'
    host.capture('ready-to-apply')
    offsets=[len(c.p.text()) for c in (host,guest)]
    host.w.click(520,455)
    host.w.cvar('ui_jarRemixResult',serial+' 1')
    for c in (host,guest):
        c.w.cvar('ui_jarRemixTarget',target)
        c.check(ui_jarRemixActive='',ui_jarRemixEdit=int(c is host))
    host.capture('applied')
    guest.capture('rules-live')
    guest.click('rules-queued',513,455)
    guest.esc('guest-pause')
    host.esc('host-pause')
    host.click('party-rules',94,129)
    host.esc('party-return')
    host.p.do(f'cmd jar_campaign_apply {serial} 0:0:0')
    host.w.cvar('ui_jarRemixResult',serial+' 0')
    host.check(ui_jarRemixTarget=target)
    host.click('edit-again',295,129)
    host.check(ui_jarRemixSeed='16777217')
    host.click('clear',228,455)
    host.w.click(520,455)
    for c,offset in zip((host,guest),offsets):
        c.w.cvar('ui_jarRemixTarget','0:0:0')
        assert 'CM_LoadMap(' not in c.p.text()[offset:]
    host.capture('off-again')
    host.verify_titles({'main-display':['pause-display'],'main-interface':['pause-interface'],
                        'pause-off':['display-return','interface-return']})
    # The status badge to the right of the title changes after the server replies.
    host.verify_titles({'brightness':['ready-to-apply','applied']},right=.36)
    guest.verify_titles({'rules-off':['rules-live','rules-queued']})
    host.verify_help((252,385,608,411),['pause-help-'+name for name in
                     ('edit','settings','interface','video','display','idle')],
                     [('pause-off','pause-help-idle')])
    host.verify_help((32,400,608,423),['editor-help-'+name for name in ('sound','view','move','apply')])
    # A full-screen menu must remain visible on a sky-portal map even on
    # frames without a world pass. Check the section rail in addition to titles.
    from PIL import Image
    for c,labels in ((host,('pause-off','edit-off','applied','party-rules','off-again')),
                     (guest,('pause-off','rules-off','rules-live','rules-queued'))):
        for label in labels:
            with Image.open(c.results/f'{c.name}-{label}.png') as shot:
                sx,sy=shot.width/640,shot.height/480
                line=[shot.getpixel((round(x*sx),round(108*sy))) for x in range(35,85)]
                assert sum(sum(pixel[:3])>470 for pixel in line)>=42, (c.name,label)
    for label,pending in (('ready-to-apply',True),('applied',False),('clear',True),('off-again',False)):
        with Image.open(host.results/f'{host.name}-{label}.png') as shot:
            red,green,blue=shot.getpixel((round(237*shot.width/640),round(49*shot.height/480)))[:3]
            assert green>170 and (red-blue if pending else blue-red)>50, (label,red,green,blue)
    final=wait_status(lab,both,jar_campaign=1,sv_maxclients=4)
    assert not final.get('jar_remix') and final['mapname']==initial['mapname']
    report['verified']=dict(map=initial['mapname'],live=target,guest_denied=True,
                            rejected_invalid_and_stale=True,cleared=True,no_map_reload=True)
    guest.close()
    lab.stop(host.p)


def coop(lab,report,*,resume=False,custom=False):
    c=Control(lab,report,network=True,home=lab.host)
    c.click('campaign',129,174)
    if resume:
        c.check(ui_jarCampaignSlot0=report['privateEntry'])
    c.click('hostcoop',442,214)
    rules=choose_remix(c) if custom else ''
    if resume:
        c.final_click('continue-from-private',305,309)
    else:
        c.final_click('start',135,309)
    first=wait_status(lab,[c.name],jar_campaign=1,jar_sandbox=0,sv_maxclients=4)
    assert first.get('jar_remix','')==rules, first
    guest=direct_join(lab,report,'Guest','campaign')
    joined=wait_status(lab,[c.name,guest.name],jar_campaign=1,jar_sandbox=0,sv_maxclients=4)
    assert joined.get('jar_remix','')==rules,joined
    if custom:
        c.check(ui_jarRemixActive=rules)
        guest.check(ui_jarRemixActive=rules)
        report['remix']=rules
    c.esc('host-controls')
    guest.esc('guest-controls')
    if custom:
        report['summary']={p.name:view_randomizer(p,previous,rules) for p,previous in
                           ((c,'host-controls'),(guest,'guest-controls'))}
    if resume:
        # Edit an originally unseeded party without regenerating its world.
        # Keep the longest legal seed exact through both slot browsers.
        c.w.cvar('ui_jarRemixEdit','1')
        c.click('edit-rules',295,129)
        c.click('weapons',143,208)
        c.click('per-event',479,144)
        def enter_seed(value):
            c.w.click(167,143)
            for ch in value:
                c.w.post(WM_CHAR,ord(ch),1)
            c.w.cvar('ui_jarRemixSeed',value)
            tap(c.w,0x0d)
        enter_seed('2147483648')
        c.click('seed-warning',520,455)
        c.check(ui_jarRemixTarget='0:0:0')
        enter_seed('2147483647')
        c.w.point(520,455)
        c.capture('seed-corrected')
        c.check(ui_jarRemixTarget='0:0:0')
        c.verify_help((32,400,608,423),['seed-warning','seed-corrected'])
        c.w.click(520,455)
        target=report['savedTarget']='1:2147483647:1'
        for peer in (c,guest):
            peer.w.cvar('ui_jarRemixTarget',target)
            peer.check(ui_jarRemixActive='',ui_jarRemixEdit=int(peer is c))
        c.capture('applied')
        c.esc('back-to-pause')
    c.click('campaign-panel',504,351)
    # Simulate interrupted saves in this disposable party. A leftover
    # generation or summary must never look like a free manual slot.
    saves=lab.host/'campaign'/('party-'+report['party'])/lab.mod.name/'campaign'
    samples={'slot-7-a.dat':b'partial body','slot-8.txt':b'kor1 31 1\n','slot-9-b-commit.dat':b'partial index'}
    for path,data in samples.items():
        assert not (saves/path).exists()
        (saves/path).write_bytes(data)
    offset=len(c.p.text())
    c.final_click('save-slots',149,177,entry=False)
    c.w.wait_text(offset,' : jar_campaign_slots ')
    c.live_shot('save-slots')
    c.live_click(166,352)
    c.live_click(485,455)
    c.live_shot('replace-warning')
    assert all((saves/path).read_bytes()==data for path,data in samples.items()), 'Save replaced without confirmation'
    assert not list(saves.glob('slot-8-*.dat'))
    reply=re.findall(r' : jar_campaign_slots ([^\r\n]+)',c.p.text()[offset:])[-1].split()
    assert len(reply)==(40 if custom and reply[0]!='0' else 30) and reply[21:30]==['0','1','0']*3,reply
    if len(reply)==40:
        assert reply[30:]==[rules]+['-']*9,reply
    c.live_click(166,155)
    c.live_shot('manual-slot')
    offset=len(c.p.text())
    c.live_click(485,455)
    c.w.wait_text(offset,' : jar_campaign_slots ')
    c.live_shot('save-now')
    reply=re.findall(r' : jar_campaign_slots ([^\r\n]+)',c.p.text()[offset:])[-1].split()
    assert len(reply)==(40 if custom or resume else 30) and int(reply[3])>0 and reply[5]=='2' and reply[21:30]==['0','1','0']*3,reply
    if resume:
        assert reply[31:]==['0:0:0/'+target]+['-']*8,reply
        report['savedPreview']=reply[31]
    if custom:
        assert reply[31:]==[rules]+['-']*8,reply
        assert reply[30]==(rules if reply[0]!='0' else '-'),reply
    print('Manual summaries',[(p.name,p.read_text().strip()) for p in saves.glob('slot-*.txt')],flush=True)
    guest.close()
    c.live_click(99,456)
    c.live_click(99,456)
    c.live_click(315,456)
    c.live_shot('manager')
    c.live_click(480,290)
    c.live_shot('confirm-stop')
    c.w.press_mouse(480,290)
    c.p.wait('JA:R host: Server stopped.',25)
    assert server_status(lab.port)==({},[])
    assert (saves/'slot-1.txt').is_file(),'No manual save summary'
    if resume:
        close_campaign_client(lab,c,'host')


def campaign_switch(lab,report):
    """Continue solo with a guest, apply new rules, then load the edited save alone."""
    saves=lab.host/'campaign'/('party-'+report['party'])/lab.mod.name/'campaign'
    c=Control(lab,report,'Private',network=True,home=lab.host)
    c.click('campaign',129,174)
    c.final_click('new',134,220)
    wait_status(lab,[c.name],jar_campaign=1,jar_sandbox=0,sv_maxclients=1,mapname='yavin1')
    leave_private_campaign(lab,c,saves,'new')
    report['privateEntry']=(saves/'slot-0.txt').read_text().strip()
    assert report['privateEntry']=='yavin1 0 1'

    coop(lab,report,resume=True)
    report['withGuest']=(saves/'slot-1.txt').read_text().strip()
    assert report['withGuest']=='yavin1 0 2'

    def manual_slot():
        return {p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in saves.glob('slot-1*')}

    before=manual_slot()
    assert any(name.endswith('-commit.dat') for name in before)
    c=Control(lab,report,'PrivateAgain',network=True,home=lab.host)
    c.click('campaign',129,174)
    c.check(ui_jarCampaignSlot1=report['withGuest']+' '+report['savedPreview'])
    c.click('saves',113,310)
    c.click('saved-with-guest',121,155)
    c.final_click('load',491,452)
    wait_status(lab,[c.name],jar_campaign=1,jar_sandbox=0,sv_maxclients=1,mapname='yavin1')
    log=saves.parent/'qconsole.log'
    deadline=time.monotonic()+20
    while time.monotonic()<deadline:
        data=log.read_text(errors='replace')
        restored=re.search(r'Campaign checkpoint restored 1, 1 returning, 1 players, leader 0\b',data)
        if restored:
            report['backToSolo']=restored.group()
            break
        time.sleep(.25)
    assert 'backToSolo' in report,'The solo server did not restore the two-player world'
    c.w.cvar('ui_jarRemixTarget',report['savedTarget'])
    c.check(ui_jarRemixActive='',ui_jarRemixPrivate=1,ui_jarRemixEdit=0)
    c.esc('private-pause')
    c.click('private-rules',90,129)
    c.click('private-next-map',510,455)
    c.esc('private-back')
    c.esc('private-resumed')
    leave_private_campaign(lab,c,saves,'load')
    assert manual_slot()==before,'Loading privately changed the shared manual checkpoint'
    report['preserved']=True


def solo(lab,report):
    c=Control(lab,report,network=True)
    c.click('sandbox',131,233)
    c.click('solo',122,179)
    c.final_click('launch',520,454)
    c.check(sv_maxclients=1,sv_jarSolo=1,jar_sandbox=1,jar_playerTools=1)
    assert server_status(lab.port)==({},[])


def hosted(lab,report):
    c=Control(lab,report,network=True,home=lab.host)
    c.click('sandbox',131,233)
    c.click('setup',126,233)
    c.final_click('launch',520,453)
    wait_status(lab,[c.name],jar_sandbox=1,mapname='mp/ffa3')
    guest=direct_join(lab,report,'Guest','sandbox')
    wait_status(lab,[c.name,guest.name],jar_sandbox=1,mapname='mp/ffa3')
    guest.close()
    c.p.do('jar_manager_stop')
    c.p.wait('JA:R host: Server stopped.',25)
    assert server_status(lab.port)==({},[])


def classic_join(lab,report):
    c=Control(lab,report,network=True)
    c.click('multiplayer',122,292)
    c.click('ffa',131,173)
    c.final_click('begin',520,454)
    c.check(g_gametype=0,jar_sandbox=0,sv_cheats=0)
    wait_status(lab,[c.name],jar_sandbox=0,g_gametype=0)
    guest=direct_join(lab,report,'Guest','classic')
    wait_status(lab,[c.name,guest.name],jar_sandbox=0,g_gametype=0)
    guest.close()


def practice(lab,report):
    c=Control(lab,report,network=True,settings=('set bot_enable 1',))
    c.click('multiplayer',134,292)
    c.click('quickplay',435,300)
    c.click('match-options',516,450)
    c.click('bots',127,366)
    c.click('bot-selected',190,132)
    print('Requested bot',c.inspect('ui_redteam1'),flush=True)
    c.click('bots-done',320,412)
    c.final_click('play',515,455)
    c.check(jar_sandbox=0,g_gametype=0,sv_cheats=0,dedicated=0)
    until=time.monotonic()+10
    while time.monotonic()<until:
        names=server_status(lab.port)[1]
        if len(names)>1: break
        time.sleep(.3)
    print('Players',names,flush=True)
    assert c.name in names and len(names)>=2, names
    c.log[-1]['bot_joined']=True


def picker(lab,report):
    from mp_listen_host_maps import TITLES, launch_from_card
    from contextlib import ExitStack
    for level in TITLES:
        evidence=lab.results/level
        evidence.mkdir()
        port=open_ports()
        with ExitStack() as stack:
            owner=lab.suite['Player']("Host",lab.mod,lab.game/(level+'-host'),evidence,port,"",
                         startup={"in_nograb":1,"r_mode":3,"ui_jarHostPort":port,"ui_jarHostPersistent":0})
            report['pids'].append(owner.process.pid)
            stack.callback(owner.close)
            info=launch_from_card(owner,lab.mod,level)
            owner.ready()
            guest=lab.suite['Player']("Guest",lab.mod,lab.game/(level+'-guest'),evidence,lab.suite['free_port'](),f'connect 127.0.0.1:{port}')
            report['pids'].append(guest.process.pid)
            stack.callback(guest.close)
            guest.ready()
            for p in (owner,guest):
                start=len(p.text()); p.do('viewpos')
                assert f'maps/{level}.bsp' in p.text()[start:]
                assert 'SDL audio driver is "dummy"' in p.text()
                report['drivers'][level+'-'+p.name]=re.findall(r'SDL audio driver is "([^"]+)"',p.text())
                assert set(report['drivers'][level+'-'+p.name]) == {'dummy'}
            report['clients'][level]=info
            print(level,info,flush=True)
            guest.close()
            owner.do('jar_manager_stop')
            owner.wait('JA:R host: Server stopped.',25)
            assert server_status(port)==({},[])

CASES={case.__name__:case for case in (pages,configuration,navigation,seed_edit,solo,hosted,practice,multiplayer,classic_join,campaign,coop,remix,live_rules,picker,
                                        campaign_rejoin,campaign_switch,sandbox_rejoin,duplicate_host)}


def private_run(args):
    isolation.ensure_test_desktop()
    isolation.require_private_desktop()
    # Independent manager processes reserve the party name across test desktops.
    report=dict(pids=[],clients={},drivers={},party='qa'+secrets.token_hex(6),renderer=args.renderer,size=args.size,
                private_desktop=True,noninteractive=not isolation.station_desktop()[2])
    try:
        with laboratory(args) as lab:
            CASES[args.case](lab,report)
    finally:
        if args.results.exists():
            (args.results/'steps.json').write_text(json.dumps(report,indent=2)+'\n')


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    if not __debug__:
        parser.error('Run the test with assertions enabled')
    for arg in ('results','package','game-data','build'):
        parser.add_argument('--'+arg,type=Path,required=True)
    parser.add_argument('--case',choices=CASES,default='pages')
    parser.add_argument('--renderer',choices=('rdjar-mp-vanilla','rdjar-mp-rend2'),default='rdjar-mp-vanilla')
    parser.add_argument('--size',choices=('800x600','1280x720','1280x1024','1920x1080'),default='800x600')
    args=parser.parse_args()
    if args.case=='picker' and (args.size!='800x600' or args.renderer!='rdjar-mp-vanilla'):
        parser.error('The picker fixture uses its own video modes')
    for arg in ('results','package','game_data','build'):
        setattr(args,arg,getattr(args,arg).resolve())
    if 'JAR_TEST_DESKTOP' in os.environ:
        return private_run(args)
    if not isolation.station_desktop()[2]:
        parser.error('The desktop observer must start outside the test station')
    if args.results.exists():
        parser.error('Choose a fresh result directory')
    ready,stop=threading.Event(),threading.Event()
    seen=set()
    stats=dict(samples=0,clip_changes=0,pointer_position_changes=0)
    errors=[]
    observe=runpy.run_path(str(SCRIPTS/'test-mp-desktop-lifecycle.py'))['observe']
    def observer():
        try: observe(ready,stop,stats,seen)
        except Exception as error:
            errors.append(error)
            ready.set()
    t=threading.Thread(target=observer,daemon=True)
    t.start()
    try:
        if not ready.wait(5) or errors:
            raise RuntimeError(errors or 'Cannot start desktop observer')
        try: isolation.ensure_test_desktop()
        except SystemExit as e: code=e.code
        else: raise RuntimeError('Expected worker in an isolated desktop')
    finally:
        stop.set()
        t.join()
    if errors or not seen or not stats['samples']:
        raise RuntimeError(errors or 'Observer did not run')
    if (args.results/'steps.json').is_file():
        report=json.loads((args.results/'steps.json').read_text())
        stats['observed_test_foreground_or_keyboard_events']=len(seen.intersection(report['pids']))
        stats['worker_exit']=code
        stats['modules']={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in args.build.iterdir() if p.suffix in ('.dll','.exe')}
        (args.results/'result.json').write_text(json.dumps(stats,indent=2)+'\n')
        print(stats,flush=True)
        assert not stats['observed_test_foreground_or_keyboard_events']
        assert not stats['clip_changes'], 'Review cursor clipping during the test'
    elif not code:
        raise RuntimeError('No private worker evidence was recorded')
    if code:
        raise SystemExit(code)


if __name__ == '__main__':
    main()
