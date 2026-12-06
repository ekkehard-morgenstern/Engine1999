/*
    Engine1999 - A 2D games engine written in C
    Copyright (C) 2026  Ekkehard Morgenstern

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <https://www.gnu.org/licenses/>.

    ADDITIONAL PERMISSION (GPLv3 section 7): the Engine1999 Runtime Exception
        applies. Programs written in the built-in programming language, and
        executables made from them with BUILD, do not fall under this license
        as the exception describes (see the file LICENSE-EXCEPTION).

    CONTACT INFO:
        E-Mail: ekkehard@ekkehardmorgenstern.de
        Mail: Ekkehard Morgenstern, Mozartstr. 1, D-76744 Woerth am Rhein,
              Germany, Europe
*/
#include <stdarg.h>
#include "av.h"
#include "avcap.h"
#include "avstmt.h"
#include "sdlmain.h"
#include "sdlscreen.h"
#include "sdlscript.h"
#include "sdldump.h"
#include "assertlog.h"
#include "fixclock.h"
#include "sdlevent.h"
#include "sdlaudio.h"
#include "fulledit.h"
#include "monitor.h"
#include "basrepl.h"
#include "basdebug.h"
#include "gfxops.h"
#include "w3d.h"
#include "m3d.h"
#include "m3dgl.h"
#include "m3dworld.h"
#include "jsonops.h"
#include "w3dworld.h"
#include "gfxfile.h"
#include "shot.h"
#include "iodev.h"
#include "mouse.h"
#include "gfxcore.h"
#include "ui.h"
#include "policy.h"
#include "joy.h"
#include "keyseq.h"
#include "sdlutil.h"
#include "version.h"
#include "ansi.h"

static const char warranty[] =
"  15. Disclaimer of Warranty.\n"
"\n"
"  THERE IS NO WARRANTY FOR THE PROGRAM, TO THE EXTENT PERMITTED BY\n"
"APPLICABLE LAW.  EXCEPT WHEN OTHERWISE STATED IN WRITING THE COPYRIGHT\n"
"HOLDERS AND/OR OTHER PARTIES PROVIDE THE PROGRAM \"AS IS\" WITHOUT WARRANTY\n"
"OF ANY KIND, EITHER EXPRESSED OR IMPLIED, INCLUDING, BUT NOT LIMITED TO,\n"
"THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR\n"
"PURPOSE.  THE ENTIRE RISK AS TO THE QUALITY AND PERFORMANCE OF THE PROGRAM\n"
"IS WITH YOU.  SHOULD THE PROGRAM PROVE DEFECTIVE, YOU ASSUME THE COST OF\n"
"ALL NECESSARY SERVICING, REPAIR OR CORRECTION.\n"
"\n"
"  16. Limitation of Liability.\n"
"\n"
"  IN NO EVENT UNLESS REQUIRED BY APPLICABLE LAW OR AGREED TO IN WRITING\n"
"WILL ANY COPYRIGHT HOLDER, OR ANY OTHER PARTY WHO MODIFIES AND/OR CONVEYS\n"
"THE PROGRAM AS PERMITTED ABOVE, BE LIABLE TO YOU FOR DAMAGES, INCLUDING ANY\n"
"GENERAL, SPECIAL, INCIDENTAL OR CONSEQUENTIAL DAMAGES ARISING OUT OF THE\n"
"USE OR INABILITY TO USE THE PROGRAM (INCLUDING BUT NOT LIMITED TO LOSS OF\n"
"DATA OR DATA BEING RENDERED INACCURATE OR LOSSES SUSTAINED BY YOU OR THIRD\n"
"PARTIES OR A FAILURE OF THE PROGRAM TO OPERATE WITH ANY OTHER PROGRAMS),\n"
"EVEN IF SUCH HOLDER OR OTHER PARTY HAS BEEN ADVISED OF THE POSSIBILITY OF\n"
"SUCH DAMAGES.\n"
"\n"
"  17. Interpretation of Sections 15 and 16.\n"
"\n"
"  If the disclaimer of warranty and limitation of liability provided\n"
"above cannot be given local legal effect according to their terms,\n"
"reviewing courts shall apply local law that most closely approximates\n"
"an absolute waiver of all civil liability in connection with the\n"
"Program, unless a warranty or assumption of liability accompanies a\n"
"copy of the Program in return for a fee.\n\n";

static const char copying[] =
"                    GNU GENERAL PUBLIC LICENSE\n"
"                       Version 3, 29 June 2007\n"
"\n"
" Copyright (C) 2007 Free Software Foundation, Inc. <https://fsf.org/>\n"
" Everyone is permitted to copy and distribute verbatim copies\n"
" of this license document, but changing it is not allowed.\n"
"\n"
"                            Preamble\n"
"\n"
"  The GNU General Public License is a free, copyleft license for\n"
"software and other kinds of works.\n"
"\n"
"  The licenses for most software and other practical works are designed\n"
"to take away your freedom to share and change the works.  By contrast,\n"
"the GNU General Public License is intended to guarantee your freedom to\n"
"share and change all versions of a program--to make sure it remains free\n"
"software for all its users.  We, the Free Software Foundation, use the\n"
"GNU General Public License for most of our software; it applies also to\n"
"any other work released this way by its authors.  You can apply it to\n"
"your programs, too.\n"
"\n"
"  When we speak of free software, we are referring to freedom, not\n"
"price.  Our General Public Licenses are designed to make sure that you\n"
"have the freedom to distribute copies of free software (and charge for\n"
"them if you wish), that you receive source code or can get it if you\n"
"want it, that you can change the software or use pieces of it in new\n"
"free programs, and that you know you can do these things.\n"
"\n"
"  To protect your rights, we need to prevent others from denying you\n"
"these rights or asking you to surrender the rights.  Therefore, you have\n"
"certain responsibilities if you distribute copies of the software, or if\n"
"you modify it: responsibilities to respect the freedom of others.\n"
"\n"
"  For example, if you distribute copies of such a program, whether\n"
"gratis or for a fee, you must pass on to the recipients the same\n"
"freedoms that you received.  You must make sure that they, too, receive\n"
"or can get the source code.  And you must show them these terms so they\n"
"know their rights.\n"
"\n"
"  Developers that use the GNU GPL protect your rights with two steps:\n"
"(1) assert copyright on the software, and (2) offer you this License\n"
"giving you legal permission to copy, distribute and/or modify it.\n"
"\n"
"  For the developers' and authors' protection, the GPL clearly explains\n"
"that there is no warranty for this free software.  For both users' and\n"
"authors' sake, the GPL requires that modified versions be marked as\n"
"changed, so that their problems will not be attributed erroneously to\n"
"authors of previous versions.\n"
"\n"
"  Some devices are designed to deny users access to install or run\n"
"modified versions of the software inside them, although the manufacturer\n"
"can do so.  This is fundamentally incompatible with the aim of\n"
"protecting users' freedom to change the software.  The systematic\n"
"pattern of such abuse occurs in the area of products for individuals to\n"
"use, which is precisely where it is most unacceptable.  Therefore, we\n"
"have designed this version of the GPL to prohibit the practice for those\n"
"products.  If such problems arise substantially in other domains, we\n"
"stand ready to extend this provision to those domains in future versions\n"
"of the GPL, as needed to protect the freedom of users.\n"
"\n"
"  Finally, every program is threatened constantly by software patents.\n"
"States should not allow patents to restrict development and use of\n"
"software on general-purpose computers, but in those that do, we wish to\n"
"avoid the special danger that patents applied to a free program could\n"
"make it effectively proprietary.  To prevent this, the GPL assures that\n"
"patents cannot be used to render the program non-free.\n"
"\n"
"  The precise terms and conditions for copying, distribution and\n"
"modification follow.\n"
"\n"
"                       TERMS AND CONDITIONS\n"
"\n"
"  0. Definitions.\n"
"\n"
"  \"This License\" refers to version 3 of the GNU General Public License.\n"
"\n"
"  \"Copyright\" also means copyright-like laws that apply to other kinds of\n"
"works, such as semiconductor masks.\n"
"\n"
"  \"The Program\" refers to any copyrightable work licensed under this\n"
"License.  Each licensee is addressed as \"you\".  \"Licensees\" and\n"
"\"recipients\" may be individuals or organizations.\n"
"\n"
"  To \"modify\" a work means to copy from or adapt all or part of the work\n"
"in a fashion requiring copyright permission, other than the making of an\n"
"exact copy.  The resulting work is called a \"modified version\" of the\n"
"earlier work or a work \"based on\" the earlier work.\n"
"\n"
"  A \"covered work\" means either the unmodified Program or a work based\n"
"on the Program.\n"
"\n"
"  To \"propagate\" a work means to do anything with it that, without\n"
"permission, would make you directly or secondarily liable for\n"
"infringement under applicable copyright law, except executing it on a\n"
"computer or modifying a private copy.  Propagation includes copying,\n"
"distribution (with or without modification), making available to the\n"
"public, and in some countries other activities as well.\n"
"\n"
"  To \"convey\" a work means any kind of propagation that enables other\n"
"parties to make or receive copies.  Mere interaction with a user through\n"
"a computer network, with no transfer of a copy, is not conveying.\n"
"\n"
"  An interactive user interface displays \"Appropriate Legal Notices\"\n"
"to the extent that it includes a convenient and prominently visible\n"
"feature that (1) displays an appropriate copyright notice, and (2)\n"
"tells the user that there is no warranty for the work (except to the\n"
"extent that warranties are provided), that licensees may convey the\n"
"work under this License, and how to view a copy of this License.  If\n"
"the interface presents a list of user commands or options, such as a\n"
"menu, a prominent item in the list meets this criterion.\n"
"\n"
"  1. Source Code.\n"
"\n"
"  The \"source code\" for a work means the preferred form of the work\n"
"for making modifications to it.  \"Object code\" means any non-source\n"
"form of a work.\n"
"\n"
"  A \"Standard Interface\" means an interface that either is an official\n"
"standard defined by a recognized standards body, or, in the case of\n"
"interfaces specified for a particular programming language, one that\n"
"is widely used among developers working in that language.\n"
"\n"
"  The \"System Libraries\" of an executable work include anything, other\n"
"than the work as a whole, that (a) is included in the normal form of\n"
"packaging a Major Component, but which is not part of that Major\n"
"Component, and (b) serves only to enable use of the work with that\n"
"Major Component, or to implement a Standard Interface for which an\n"
"implementation is available to the public in source code form.  A\n"
"\"Major Component\", in this context, means a major essential component\n"
"(kernel, window system, and so on) of the specific operating system\n"
"(if any) on which the executable work runs, or a compiler used to\n"
"produce the work, or an object code compile and go system used to run it.\n"
"\n"
"  The \"Corresponding Source\" for a work in object code form means all\n"
"the source code needed to generate, install, and (for an executable\n"
"work) run the object code and to modify the work, including scripts to\n"
"control those activities.  However, it does not include the work's\n"
"System Libraries, or general-purpose tools or generally available free\n"
"programs which are used unmodified in performing those activities but\n"
"which are not part of the work.  For example, Corresponding Source\n"
"includes interface definition files associated with source files for\n"
"the work, and the source code for shared libraries and dynamically\n"
"linked subprograms that the work is specifically designed to require,\n"
"such as by intimate data communication or control flow between those\n"
"subprograms and other parts of the work.\n"
"\n"
"  The Corresponding Source need not include anything that users\n"
"can regenerate automatically from other parts of the Corresponding\n"
"Source.\n"
"\n"
"  The Corresponding Source for a work in source code form is that\n"
"same work.\n"
"\n"
"  2. Basic Permissions.\n"
"\n"
"  All rights granted under this License are granted for the term of\n"
"copyright on the Program, and are irrevocable provided the stated\n"
"conditions are met.  This License explicitly affirms your unlimited\n"
"permission to run the unmodified Program.  The output from running a\n"
"covered work is covered by this License only if the output, given its\n"
"content, constitutes a covered work.  This License acknowledges your\n"
"rights of fair use or other equivalent, as provided by copyright law.\n"
"\n"
"  You may make, run and propagate covered works that you do not\n"
"convey, without conditions so long as your license otherwise remains\n"
"in force.  You may convey covered works to others for the sole purpose\n"
"of having them make modifications exclusively for you, or provide you\n"
"with facilities for running those works, provided that you comply with\n"
"the terms of this License in conveying all material for which you do\n"
"not control copyright.  Those thus making or running the covered works\n"
"for you must do so exclusively on your behalf, under your direction\n"
"and control, on terms that prohibit them from making any copies of\n"
"your copyrighted material outside their relationship with you.\n"
"\n"
"  Conveying under any other circumstances is permitted solely under\n"
"the conditions stated below.  Sublicensing is not allowed; section 10\n"
"makes it unnecessary.\n"
"\n"
"  3. Protecting Users' Legal Rights From Anti-Circumvention Law.\n"
"\n"
"  No covered work shall be deemed part of an effective technological\n"
"measure under any applicable law fulfilling obligations under article\n"
"11 of the WIPO copyright treaty adopted on 20 December 1996, or\n"
"similar laws prohibiting or restricting circumvention of such\n"
"measures.\n"
"\n"
"  When you convey a covered work, you waive any legal power to forbid\n"
"circumvention of technological measures to the extent such circumvention\n"
"is effected by exercising rights under this License with respect to\n"
"the covered work, and you disclaim any intention to limit operation or\n"
"modification of the work as a means of enforcing, against the work's\n"
"users, your or third parties' legal rights to forbid circumvention of\n"
"technological measures.\n"
"\n"
"  4. Conveying Verbatim Copies.\n"
"\n"
"  You may convey verbatim copies of the Program's source code as you\n"
"receive it, in any medium, provided that you conspicuously and\n"
"appropriately publish on each copy an appropriate copyright notice;\n"
"keep intact all notices stating that this License and any\n"
"non-permissive terms added in accord with section 7 apply to the code;\n"
"keep intact all notices of the absence of any warranty; and give all\n"
"recipients a copy of this License along with the Program.\n"
"\n"
"  You may charge any price or no price for each copy that you convey,\n"
"and you may offer support or warranty protection for a fee.\n"
"\n"
"  5. Conveying Modified Source Versions.\n"
"\n"
"  You may convey a work based on the Program, or the modifications to\n"
"produce it from the Program, in the form of source code under the\n"
"terms of section 4, provided that you also meet all of these conditions:\n"
"\n"
"    a) The work must carry prominent notices stating that you modified\n"
"    it, and giving a relevant date.\n"
"\n"
"    b) The work must carry prominent notices stating that it is\n"
"    released under this License and any conditions added under section\n"
"    7.  This requirement modifies the requirement in section 4 to\n"
"    \"keep intact all notices\".\n"
"\n"
"    c) You must license the entire work, as a whole, under this\n"
"    License to anyone who comes into possession of a copy.  This\n"
"    License will therefore apply, along with any applicable section 7\n"
"    additional terms, to the whole of the work, and all its parts,\n"
"    regardless of how they are packaged.  This License gives no\n"
"    permission to license the work in any other way, but it does not\n"
"    invalidate such permission if you have separately received it.\n"
"\n"
"    d) If the work has interactive user interfaces, each must display\n"
"    Appropriate Legal Notices; however, if the Program has interactive\n"
"    interfaces that do not display Appropriate Legal Notices, your\n"
"    work need not make them do so.\n"
"\n"
"  A compilation of a covered work with other separate and independent\n"
"works, which are not by their nature extensions of the covered work,\n"
"and which are not combined with it such as to form a larger program,\n"
"in or on a volume of a storage or distribution medium, is called an\n"
"\"aggregate\" if the compilation and its resulting copyright are not\n"
"used to limit the access or legal rights of the compilation's users\n"
"beyond what the individual works permit.  Inclusion of a covered work\n"
"in an aggregate does not cause this License to apply to the other\n"
"parts of the aggregate.\n"
"\n"
"  6. Conveying Non-Source Forms.\n"
"\n"
"  You may convey a covered work in object code form under the terms\n"
"of sections 4 and 5, provided that you also convey the\n"
"machine-readable Corresponding Source under the terms of this License,\n"
"in one of these ways:\n"
"\n"
"    a) Convey the object code in, or embodied in, a physical product\n"
"    (including a physical distribution medium), accompanied by the\n"
"    Corresponding Source fixed on a durable physical medium\n"
"    customarily used for software interchange.\n"
"\n"
"    b) Convey the object code in, or embodied in, a physical product\n"
"    (including a physical distribution medium), accompanied by a\n"
"    written offer, valid for at least three years and valid for as\n"
"    long as you offer spare parts or customer support for that product\n"
"    model, to give anyone who possesses the object code either (1) a\n"
"    copy of the Corresponding Source for all the software in the\n"
"    product that is covered by this License, on a durable physical\n"
"    medium customarily used for software interchange, for a price no\n"
"    more than your reasonable cost of physically performing this\n"
"    conveying of source, or (2) access to copy the\n"
"    Corresponding Source from a network server at no charge.\n"
"\n"
"    c) Convey individual copies of the object code with a copy of the\n"
"    written offer to provide the Corresponding Source.  This\n"
"    alternative is allowed only occasionally and noncommercially, and\n"
"    only if you received the object code with such an offer, in accord\n"
"    with subsection 6b.\n"
"\n"
"    d) Convey the object code by offering access from a designated\n"
"    place (gratis or for a charge), and offer equivalent access to the\n"
"    Corresponding Source in the same way through the same place at no\n"
"    further charge.  You need not require recipients to copy the\n"
"    Corresponding Source along with the object code.  If the place to\n"
"    copy the object code is a network server, the Corresponding Source\n"
"    may be on a different server (operated by you or a third party)\n"
"    that supports equivalent copying facilities, provided you maintain\n"
"    clear directions next to the object code saying where to find the\n"
"    Corresponding Source.  Regardless of what server hosts the\n"
"    Corresponding Source, you remain obligated to ensure that it is\n"
"    available for as long as needed to satisfy these requirements.\n"
"\n"
"    e) Convey the object code using peer-to-peer transmission, provided\n"
"    you inform other peers where the object code and Corresponding\n"
"    Source of the work are being offered to the general public at no\n"
"    charge under subsection 6d.\n"
"\n"
"  A separable portion of the object code, whose source code is excluded\n"
"from the Corresponding Source as a System Library, need not be\n"
"included in conveying the object code work.\n"
"\n"
"  A \"User Product\" is either (1) a \"consumer product\", which means any\n"
"tangible personal property which is normally used for personal, family,\n"
"or household purposes, or (2) anything designed or sold for incorporation\n"
"into a dwelling.  In determining whether a product is a consumer product,\n"
"doubtful cases shall be resolved in favor of coverage.  For a particular\n"
"product received by a particular user, \"normally used\" refers to a\n"
"typical or common use of that class of product, regardless of the status\n"
"of the particular user or of the way in which the particular user\n"
"actually uses, or expects or is expected to use, the product.  A product\n"
"is a consumer product regardless of whether the product has substantial\n"
"commercial, industrial or non-consumer uses, unless such uses represent\n"
"the only significant mode of use of the product.\n"
"\n"
"  \"Installation Information\" for a User Product means any methods,\n"
"procedures, authorization keys, or other information required to install\n"
"and execute modified versions of a covered work in that User Product from\n"
"a modified version of its Corresponding Source.  The information must\n"
"suffice to ensure that the continued functioning of the modified object\n"
"code is in no case prevented or interfered with solely because\n"
"modification has been made.\n"
"\n"
"  If you convey an object code work under this section in, or with, or\n"
"specifically for use in, a User Product, and the conveying occurs as\n"
"part of a transaction in which the right of possession and use of the\n"
"User Product is transferred to the recipient in perpetuity or for a\n"
"fixed term (regardless of how the transaction is characterized), the\n"
"Corresponding Source conveyed under this section must be accompanied\n"
"by the Installation Information.  But this requirement does not apply\n"
"if neither you nor any third party retains the ability to install\n"
"modified object code on the User Product (for example, the work has\n"
"been installed in ROM).\n"
"\n"
"  The requirement to provide Installation Information does not include a\n"
"requirement to continue to provide support service, warranty, or updates\n"
"for a work that has been modified or installed by the recipient, or for\n"
"the User Product in which it has been modified or installed.  Access to a\n"
"network may be denied when the modification itself materially and\n"
"adversely affects the operation of the network or violates the rules and\n"
"protocols for communication across the network.\n"
"\n"
"  Corresponding Source conveyed, and Installation Information provided,\n"
"in accord with this section must be in a format that is publicly\n"
"documented (and with an implementation available to the public in\n"
"source code form), and must require no special password or key for\n"
"unpacking, reading or copying.\n"
"\n"
"  7. Additional Terms.\n"
"\n"
"  \"Additional permissions\" are terms that supplement the terms of this\n"
"License by making exceptions from one or more of its conditions.\n"
"Additional permissions that are applicable to the entire Program shall\n"
"be treated as though they were included in this License, to the extent\n"
"that they are valid under applicable law.  If additional permissions\n"
"apply only to part of the Program, that part may be used separately\n"
"under those permissions, but the entire Program remains governed by\n"
"this License without regard to the additional permissions.\n"
"\n"
"  When you convey a copy of a covered work, you may at your option\n"
"remove any additional permissions from that copy, or from any part of\n"
"it.  (Additional permissions may be written to require their own\n"
"removal in certain cases when you modify the work.)  You may place\n"
"additional permissions on material, added by you to a covered work,\n"
"for which you have or can give appropriate copyright permission.\n"
"\n"
"  Notwithstanding any other provision of this License, for material you\n"
"add to a covered work, you may (if authorized by the copyright holders of\n"
"that material) supplement the terms of this License with terms:\n"
"\n"
"    a) Disclaiming warranty or limiting liability differently from the\n"
"    terms of sections 15 and 16 of this License; or\n"
"\n"
"    b) Requiring preservation of specified reasonable legal notices or\n"
"    author attributions in that material or in the Appropriate Legal\n"
"    Notices displayed by works containing it; or\n"
"\n"
"    c) Prohibiting misrepresentation of the origin of that material, or\n"
"    requiring that modified versions of such material be marked in\n"
"    reasonable ways as different from the original version; or\n"
"\n"
"    d) Limiting the use for publicity purposes of names of licensors or\n"
"    authors of the material; or\n"
"\n"
"    e) Declining to grant rights under trademark law for use of some\n"
"    trade names, trademarks, or service marks; or\n"
"\n"
"    f) Requiring indemnification of licensors and authors of that\n"
"    material by anyone who conveys the material (or modified versions of\n"
"    it) with contractual assumptions of liability to the recipient, for\n"
"    any liability that these contractual assumptions directly impose on\n"
"    those licensors and authors.\n"
"\n"
"  All other non-permissive additional terms are considered \"further\n"
"restrictions\" within the meaning of section 10.  If the Program as you\n"
"received it, or any part of it, contains a notice stating that it is\n"
"governed by this License along with a term that is a further\n"
"restriction, you may remove that term.  If a license document contains\n"
"a further restriction but permits relicensing or conveying under this\n"
"License, you may add to a covered work material governed by the terms\n"
"of that license document, provided that the further restriction does\n"
"not survive such relicensing or conveying.\n"
"\n"
"  If you add terms to a covered work in accord with this section, you\n"
"must place, in the relevant source files, a statement of the\n"
"additional terms that apply to those files, or a notice indicating\n"
"where to find the applicable terms.\n"
"\n"
"  Additional terms, permissive or non-permissive, may be stated in the\n"
"form of a separately written license, or stated as exceptions;\n"
"the above requirements apply either way.\n"
"\n"
"  8. Termination.\n"
"\n"
"  You may not propagate or modify a covered work except as expressly\n"
"provided under this License.  Any attempt otherwise to propagate or\n"
"modify it is void, and will automatically terminate your rights under\n"
"this License (including any patent licenses granted under the third\n"
"paragraph of section 11).\n"
"\n"
"  However, if you cease all violation of this License, then your\n"
"license from a particular copyright holder is reinstated (a)\n"
"provisionally, unless and until the copyright holder explicitly and\n"
"finally terminates your license, and (b) permanently, if the copyright\n"
"holder fails to notify you of the violation by some reasonable means\n"
"prior to 60 days after the cessation.\n"
"\n"
"  Moreover, your license from a particular copyright holder is\n"
"reinstated permanently if the copyright holder notifies you of the\n"
"violation by some reasonable means, this is the first time you have\n"
"received notice of violation of this License (for any work) from that\n"
"copyright holder, and you cure the violation prior to 30 days after\n"
"your receipt of the notice.\n"
"\n"
"  Termination of your rights under this section does not terminate the\n"
"licenses of parties who have received copies or rights from you under\n"
"this License.  If your rights have been terminated and not permanently\n"
"reinstated, you do not qualify to receive new licenses for the same\n"
"material under section 10.\n"
"\n"
"  9. Acceptance Not Required for Having Copies.\n"
"\n"
"  You are not required to accept this License in order to receive or\n"
"run a copy of the Program.  Ancillary propagation of a covered work\n"
"occurring solely as a consequence of using peer-to-peer transmission\n"
"to receive a copy likewise does not require acceptance.  However,\n"
"nothing other than this License grants you permission to propagate or\n"
"modify any covered work.  These actions infringe copyright if you do\n"
"not accept this License.  Therefore, by modifying or propagating a\n"
"covered work, you indicate your acceptance of this License to do so.\n"
"\n"
"  10. Automatic Licensing of Downstream Recipients.\n"
"\n"
"  Each time you convey a covered work, the recipient automatically\n"
"receives a license from the original licensors, to run, modify and\n"
"propagate that work, subject to this License.  You are not responsible\n"
"for enforcing compliance by third parties with this License.\n"
"\n"
"  An \"entity transaction\" is a transaction transferring control of an\n"
"organization, or substantially all assets of one, or subdividing an\n"
"organization, or merging organizations.  If propagation of a covered\n"
"work results from an entity transaction, each party to that\n"
"transaction who receives a copy of the work also receives whatever\n"
"licenses to the work the party's predecessor in interest had or could\n"
"give under the previous paragraph, plus a right to possession of the\n"
"Corresponding Source of the work from the predecessor in interest, if\n"
"the predecessor has it or can get it with reasonable efforts.\n"
"\n"
"  You may not impose any further restrictions on the exercise of the\n"
"rights granted or affirmed under this License.  For example, you may\n"
"not impose a license fee, royalty, or other charge for exercise of\n"
"rights granted under this License, and you may not initiate litigation\n"
"(including a cross-claim or counterclaim in a lawsuit) alleging that\n"
"any patent claim is infringed by making, using, selling, offering for\n"
"sale, or importing the Program or any portion of it.\n"
"\n"
"  11. Patents.\n"
"\n"
"  A \"contributor\" is a copyright holder who authorizes use under this\n"
"License of the Program or a work on which the Program is based.  The\n"
"work thus licensed is called the contributor's \"contributor version\".\n"
"\n"
"  A contributor's \"essential patent claims\" are all patent claims\n"
"owned or controlled by the contributor, whether already acquired or\n"
"hereafter acquired, that would be infringed by some manner, permitted\n"
"by this License, of making, using, or selling its contributor version,\n"
"but do not include claims that would be infringed only as a\n"
"consequence of further modification of the contributor version.  For\n"
"purposes of this definition, \"control\" includes the right to grant\n"
"patent sublicenses in a manner consistent with the requirements of\n"
"this License.\n"
"\n"
"  Each contributor grants you a non-exclusive, worldwide, royalty-free\n"
"patent license under the contributor's essential patent claims, to\n"
"make, use, sell, offer for sale, import and otherwise run, modify and\n"
"propagate the contents of its contributor version.\n"
"\n"
"  In the following three paragraphs, a \"patent license\" is any express\n"
"agreement or commitment, however denominated, not to enforce a patent\n"
"(such as an express permission to practice a patent or covenant not to\n"
"sue for patent infringement).  To \"grant\" such a patent license to a\n"
"party means to make such an agreement or commitment not to enforce a\n"
"patent against the party.\n"
"\n"
"  If you convey a covered work, knowingly relying on a patent license,\n"
"and the Corresponding Source of the work is not available for anyone\n"
"to copy, free of charge and under the terms of this License, through a\n"
"publicly available network server or other readily accessible means,\n"
"then you must either (1) cause the Corresponding Source to be so\n"
"available, or (2) arrange to deprive yourself of the benefit of the\n"
"patent license for this particular work, or (3) arrange, in a manner\n"
"consistent with the requirements of this License, to extend the patent\n"
"license to downstream recipients.  \"Knowingly relying\" means you have\n"
"actual knowledge that, but for the patent license, your conveying the\n"
"covered work in a country, or your recipient's use of the covered work\n"
"in a country, would infringe one or more identifiable patents in that\n"
"country that you have reason to believe are valid.\n"
"\n"
"  If, pursuant to or in connection with a single transaction or\n"
"arrangement, you convey, or propagate by procuring conveyance of, a\n"
"covered work, and grant a patent license to some of the parties\n"
"receiving the covered work authorizing them to use, propagate, modify\n"
"or convey a specific copy of the covered work, then the patent license\n"
"you grant is automatically extended to all recipients of the covered\n"
"work and works based on it.\n"
"\n"
"  A patent license is \"discriminatory\" if it does not include within\n"
"the scope of its coverage, prohibits the exercise of, or is\n"
"conditioned on the non-exercise of one or more of the rights that are\n"
"specifically granted under this License.  You may not convey a covered\n"
"work if you are a party to an arrangement with a third party that is\n"
"in the business of distributing software, under which you make payment\n"
"to the third party based on the extent of your activity of conveying\n"
"the work, and under which the third party grants, to any of the\n"
"parties who would receive the covered work from you, a discriminatory\n"
"patent license (a) in connection with copies of the covered work\n"
"conveyed by you (or copies made from those copies), or (b) primarily\n"
"for and in connection with specific products or compilations that\n"
"contain the covered work, unless you entered into that arrangement,\n"
"or that patent license was granted, prior to 28 March 2007.\n"
"\n"
"  Nothing in this License shall be construed as excluding or limiting\n"
"any implied license or other defenses to infringement that may\n"
"otherwise be available to you under applicable patent law.\n"
"\n"
"  12. No Surrender of Others' Freedom.\n"
"\n"
"  If conditions are imposed on you (whether by court order, agreement or\n"
"otherwise) that contradict the conditions of this License, they do not\n"
"excuse you from the conditions of this License.  If you cannot convey a\n"
"covered work so as to satisfy simultaneously your obligations under this\n"
"License and any other pertinent obligations, then as a consequence you may\n"
"not convey it at all.  For example, if you agree to terms that obligate you\n"
"to collect a royalty for further conveying from those to whom you convey\n"
"the Program, the only way you could satisfy both those terms and this\n"
"License would be to refrain entirely from conveying the Program.\n"
"\n"
"  13. Use with the GNU Affero General Public License.\n"
"\n"
"  Notwithstanding any other provision of this License, you have\n"
"permission to link or combine any covered work with a work licensed\n"
"under version 3 of the GNU Affero General Public License into a single\n"
"combined work, and to convey the resulting work.  The terms of this\n"
"License will continue to apply to the part which is the covered work,\n"
"but the special requirements of the GNU Affero General Public License,\n"
"section 13, concerning interaction through a network will apply to the\n"
"combination as such.\n"
"\n"
"  14. Revised Versions of this License.\n"
"\n"
"  The Free Software Foundation may publish revised and/or new versions of\n"
"the GNU General Public License from time to time.  Such new versions will\n"
"be similar in spirit to the present version, but may differ in detail to\n"
"address new problems or concerns.\n"
"\n"
"  Each version is given a distinguishing version number.  If the\n"
"Program specifies that a certain numbered version of the GNU General\n"
"Public License \"or any later version\" applies to it, you have the\n"
"option of following the terms and conditions either of that numbered\n"
"version or of any later version published by the Free Software\n"
"Foundation.  If the Program does not specify a version number of the\n"
"GNU General Public License, you may choose any version ever published\n"
"by the Free Software Foundation.\n"
"\n"
"  If the Program specifies that a proxy can decide which future\n"
"versions of the GNU General Public License can be used, that proxy's\n"
"public statement of acceptance of a version permanently authorizes you\n"
"to choose that version for the Program.\n"
"\n"
"  Later license versions may give you additional or different\n"
"permissions.  However, no additional obligations are imposed on any\n"
"author or copyright holder as a result of your choosing to follow a\n"
"later version.\n\n"
"----------------------------------------------------------------------\n"
"ADDITIONAL PERMISSION: the text of the file LICENSE-EXCEPTION follows. Keep it\n"
"in sync with that file.\n"
"----------------------------------------------------------------------\n"
"\n"
"                      ENGINE1999 RUNTIME EXCEPTION\n"
"                            Version 1\n"
"\n"
"   Additional permission under section 7 of the GNU General Public\n"
"   License, version 3 (\"GPLv3\"), granted by the copyright holder of\n"
"   Engine1999, Ekkehard Morgenstern.\n"
"\n"
"Engine1999 (the \"Engine\") is licensed under the GPLv3 or later (see the\n"
"file LICENSE). In addition to that license you have the permissions\n"
"below. They apply to every file of the Engine that carries a reference\n"
"to this document in its license banner.\n"
"\n"
"This document is an additional permission as GPLv3 section 7 describes\n"
"it: you may remove it from a copy or modified version of the Engine that\n"
"you convey (see section 7 of the GPLv3), but then the permission is gone\n"
"from that copy, and the executables made with it are not covered.\n"
"\n"
"\n"
"0. Definitions\n"
"\n"
"   \"Program\" is a program written in the built-in programming language\n"
"   of the Engine (the BASIC dialect that the Engine tokenizes, compiles\n"
"   and runs), in any form: as a text listing (.bas), as a tokenized file\n"
"   (.e99), or embedded in an executable, together with the data files\n"
"   that it uses.\n"
"\n"
"   \"Runtime\" is the part of the Engine that the BUILD statement binds\n"
"   into an executable: the object file engine1999.o and the library\n"
"   engine.lib, built from the source code of the Engine, together with\n"
"   the data they contain (for example the fonts).\n"
"\n"
"   \"Standalone Executable\" is an executable file that the BUILD statement\n"
"   of the Engine created from a Program, or that an equivalent process\n"
"   created, if that process does no more than link the Program and the\n"
"   Runtime with the system libraries.\n"
"\n"
"\n"
"1. Programs\n"
"\n"
"   A Program is not a work based on the Engine. The GPLv3 does not apply\n"
"   to it, and its author may license it under any terms, including terms\n"
"   that do not give anybody access to its source. This also holds for the\n"
"   demo programs of the Engine, which are free for everybody to use,\n"
"   copy, change and build into executables.\n"
"\n"
"\n"
"2. Standalone Executables\n"
"\n"
"   You may propagate and convey a Standalone Executable under terms of\n"
"   your choice, including terms that do not require you to provide the\n"
"   source code of the Program or of the Runtime, even though the\n"
"   Standalone Executable contains the Runtime, provided that you meet the\n"
"   conditions of section 3.\n"
"\n"
"\n"
"3. Conditions\n"
"\n"
"   a) The Runtime is the unmodified Runtime of the Engine as published by\n"
"      its copyright holder. If you modified Engine code that ends up in\n"
"      the Standalone Executable, section 2 does not apply to the\n"
"      modified parts: then the GPLv3 applies to the Standalone Executable\n"
"      as a whole, as if this exception did not exist.\n"
"\n"
"   b) The Standalone Executable keeps the notices of the Runtime intact:\n"
"      the copyright notice and the license notice that it shows when it\n"
"      is started with the command line option --engine1999-about. You\n"
"      must not remove or change them, and you must not claim that the\n"
"      Runtime is your work. Documentation that comes with the Standalone\n"
"      Executable should say that it was made with Engine1999.\n"
"\n"
"   c) The Runtime remains under the GPLv3. This exception lets you convey\n"
"      the Standalone Executable as a whole; it does not give you the right\n"
"      to convey the Engine or the Runtime on their own, or any part of\n"
"      them taken out of the Standalone Executable, under other terms.\n"
"\n"
"\n"
"4. Other components\n"
"\n"
"   This exception covers the code of the Engine only. The libraries that a\n"
"   Standalone Executable uses keep their own licenses (SDL2: zlib license;\n"
"   the C library and the math library: LGPL). BUILD links them\n"
"   dynamically, so that they can be replaced by the user.\n"
"\n"
"\n"
"5. No warranty\n"
"\n"
"   Like the Engine, this permission is given without any warranty.\n"
"\n";


typedef struct _usrdata_t {
    int dummy;
} usrdata_t;

static void init_usrdata( usrdata_t* data ) {
    data->dummy = 0;
}

static void vblank_handler( void* usrdata ) {
    usrdata_t* data = (usrdata_t*) usrdata;
    data->dummy++;
}

static void ucase_buf( char* buf ) {
    char* p = buf; bool quote = false;
    while ( *p != '\0' ) {
        char c = *p;
        if ( c == '"' ) {
            quote = !quote;
        } else if ( !quote && c >= 'a' && c <= 'z' ) {
            *p -= 'a' - 'A';
        }
        ++p;
    }
}

static usrdata_t usrdata;
static jmp_buf ready_jump, exit_jump;

// -- BASIC host callbacks ---------------------------------------------------------
//
// The screen runs in its own thread (sdlscreen.c); the REPL and the VM run in the main thread and talk to it through
// the sdlscr_* functions: output is written to the text screen directly, keys are queued by the screen thread and
// fetched here (sdlscr_pollkey, sdlscr_getkey, sdlscr_lineinput). ESC stops a running program.

static repl_t repl;

// channel 0 is the screen; there are no other devices yet, so output to other channels is discarded
static void host_print( struct _vm_t* vm, void* usrdata, int channel, const char* text ) {
    if ( channel == 0 ) {
        sdlscr_ansi_puts( text );       // escape sequences (SGR colors) in program output are honored
    }
}

// the same for text with zero bytes (the glyphs of the control codes)
static void host_printn( struct _vm_t* vm, void* usrdata, int channel, const char* text, size_t len ) {
    if ( channel == 0 ) {
        sdlscr_ansi_write( text, len );
    }
}

// starts a new line unless the cursor is at the beginning of one
static void host_newline( void ) {
    int x = 0, y = 0;
    sdlscr_gettextcursor( &x, &y );
    if ( x != 0 ) {
        sdlscr_puts( "\n" );
    }
}

static bool break_reported = false;     // a "? Break" message was shown (a built program ends without asking after one)

static void host_report( struct _repl_t* r, const char* text ) {
    if ( strncmp( text, "? Break", 7U ) == 0 ) {
        break_reported = true;
    }
    host_newline();
    sdlscr_puts( text );
}

static void host_breakesc( struct _vm_t* vm, void* usrdata, bool on ) {
    sdlscr_setescbreak( on );
}

// CLIPBOARD$ and CLIPBOARD a$: the system clipboard through SDL
static char* host_clipget( struct _vm_t* vm, void* usrdata, size_t* len ) {
    (void) vm; (void) usrdata;
    return sdlscr_clipboard_get( len );
}

static void host_clipset( struct _vm_t* vm, void* usrdata, const char* text, size_t len ) {
    (void) vm; (void) usrdata;
    sdlscr_clipboard_set( text, len );
}

// KEY("name"): the keyboard state of SDL (see sdlscr_keydown())
static bool host_keydown( struct _vm_t* vm, void* usrdata, int keyid ) {
    return sdlscr_keydown( keyid );
}

static int host_inkey( struct _vm_t* vm, void* usrdata ) {
    return sdlscr_pollkey();
}

static int host_getkey( struct _vm_t* vm, void* usrdata, int channel ) {
    return channel == 0 ? sdlscr_getkey() : -1;
}

// INPUT: the user types the line on the screen (the echo is done by the line editor)
static char* host_input( struct _vm_t* vm, void* vmdata, int channel ) {
    if ( channel != 0 ) {
        return 0;
    }
    char buf[1024]; buf[0] = '\0';
    int ev = sdlscr_lineinput( SDLEV_BREAK, buf, sizeof(buf), vblank_handler, &usrdata );
    if ( ev & ( SDLEV_BREAK | SDLEV_SCREENWORKERFINISHED ) ) {
        return 0;
    }
    return strdup( buf );
}

static bool host_interrupt( struct _vm_t* vm, void* usrdata ) {
    return sdlscr_breakrequested();
}

static bool host_save( struct _vm_t* vm, void* usrdata, const char* filename, bool ascii ) {
    (void) ascii;
    return repl_save_program_ex( (repl_t*) usrdata, filename, vm->savemode );
}

// sound output of SOUND, PLAY, ... : the audio engine (all calls are no-ops when there is no audio device)
// sound log (debugging): ENGINE1999_SOUNDLOG=file (or - for standard error) writes every call of the sound statements to the
// audio engine, with the time in seconds, and twice a second the state of the channels (sdlaud_setlog())
static FILE* snd_logfile = 0;
static bool snd_logchecked = false;
static uint64_t snd_logstart = 0;

static FILE* snd_log( void ) {
    if ( !snd_logchecked ) {
        snd_logchecked = true;
        const char* name = getenv( "ENGINE1999_SOUNDLOG" );
        if ( name != 0 && name[0] != '\0' ) {
            snd_logfile = strcmp( name, "-" ) == 0 ? stderr : fopen( name, "w" );
            if ( snd_logfile != 0 ) {
                setvbuf( snd_logfile, 0, _IOLBF, 0 );
                snd_logstart = sdlutil_getnsec( 0 );
                sdlaud_setlog( snd_logfile, snd_logstart );
            }
        }
    }
    return snd_logfile;
}

static void snd_logf( int chan, const char* fmt, ... ) {
    FILE* f = snd_log();
    if ( f == 0 ) return;
    fprintf( f, "%.3f ", (double)( sdlutil_getnsec( 0 ) - snd_logstart ) / 1.0e9 );
    if ( chan >= 0 ) fprintf( f, "ch%d ", chan + 1 ); else fprintf( f, "all " );
    va_list ap; va_start( ap, fmt ); vfprintf( f, fmt, ap ); va_end( ap );
    fputc( '\n', f );
}

static void host_snd_tone( void* usrdata, int chan, float freq, float freq2, float vol, float beats ) {
    snd_logf( chan, "tone freq %g freq2 %g vol %g beats %g", (double) freq, (double) freq2, (double) vol, (double) beats );
    bool held = beats < 0.0f;
    if ( held ) beats = 0.0f;       // -1: held; the audio engine takes no negative durations (its cursor would run wild)
    if ( beats == 0.0f && !held ) {
        // a note of zero length: nothing sounds, but the channel's earlier tone ends (state changes only)
        sdlaud_stopchan( chan, 0.0f );
        return;
    }
    if ( freq > 0.0f && freq2 > 0.0f ) {
        sdlaud_playsweep( chan, freq, freq2, vol, beats );
    } else if ( freq > 0.0f ) {
        sdlaud_playfreq( chan, freq, vol, beats );
    } else {
        sdlaud_stopchan( chan, beats );
        return;
    }
    // the note ends after its beats, like a note of sheet music (beats -1: no end, it goes on until the next event of the channel)
    if ( !held ) sdlaud_stopchan( chan, 0.0f );
}

static void host_snd_setwave( void* usrdata, int chan, int wave ) {
    snd_logf( chan, "wave %d", wave );
    sdlaud_setwave( chan, wave );
}

static void host_snd_setinst( void* usrdata, int chan, int n, const synth_inst_t* def ) {
    snd_logf( chan, "instrument %d %s osc %d gain %g cut %g", n, def->name, def->nosc, (double) def->gain, (double) def->cutmul );
    sdlaud_setinst( chan, n, def );
}

static void host_snd_setenv( void* usrdata, int chan, float a, float d, float s, float r ) {
    snd_logf( chan, "envelope %g %g %g %g", (double) a, (double) d, (double) s, (double) r );
    sdlaud_setenvelope( chan, a, d, s, r );
}

static void host_snd_setvib( void* usrdata, int chan, float rate, float depth ) {
    snd_logf( chan, "vibrato %g %g", (double) rate, (double) depth );
    sdlaud_setvibrato( chan, rate, depth );
}

static void host_snd_chord( void* usrdata, int chan, float freq, float vol ) {
    snd_logf( chan, "chord freq %g vol %g", (double) freq, (double) vol );
    sdlaud_playchord( chan, freq, vol );
}

static void host_snd_setpan( void* usrdata, int chan, float pos ) {
    snd_logf( chan, "pan %g", (double) pos );
    sdlaud_setpan( chan, pos );
}

static void host_snd_setcut( void* usrdata, int chan, float mult, float seconds ) {
    snd_logf( chan, "cutoff %g %g", (double) mult, (double) seconds );
    sdlaud_setcutoff( chan, mult, seconds );
}

static void host_snd_settrem( void* usrdata, int chan, float rate, float depth ) {
    snd_logf( chan, "tremolo %g %g", (double) rate, (double) depth );
    sdlaud_settremolo( chan, rate, depth );
}

static void host_snd_setpitch( void* usrdata, int chan, float freq ) {
    snd_logf( chan, "pitch %g", (double) freq );
    sdlaud_setpitch( chan, freq );
}

static void host_snd_setvolume( void* usrdata, int chan, float vol ) {
    snd_logf( chan, "volume %g", (double) vol );
    sdlaud_setvolume( chan, vol );
}

static void host_snd_setbpm( void* usrdata, int bpm ) {
    snd_logf( -1, "tempo %d", bpm );
    sdlaud_setbpm( bpm );
}

static int host_snd_getbpm( void* usrdata ) {
    return sdlaud_getbpm();
}

static void host_snd_sync( void* usrdata, unsigned chanmask ) {
    snd_logf( -1, "sync mask %02x", chanmask );
    sdlaud_syncchans( chanmask );
}

static void host_snd_silence( void* usrdata, int chan ) {
    snd_logf( chan, "silence" );
    if ( chan < 0 ) {
        sdlaud_silenceall();
    } else {
        sdlaud_silencechan( chan );
    }
}

static bool host_snd_busy( void* usrdata, int chan ) {
    return sdlaud_busy( chan );
}

// -- graphics: the VM's statements and functions (gfxops.h) mapped to the sdlscr_* API ----------------

// an integer from an argument (an omitted one, GFX_NONE, is def)
static int gi( double v, int def ) {
    if ( v < -1.0e8 ) {
        return def;
    }
    return v > 1.0e6 ? 1000000 : v < -1.0e6 ? -1000000 : (int) v;
}


// -- the UI subsystem (ui.h, docs/ui-subsystem.md): widgets on the graphics layer; the program drives it with UI UPDATE (once a frame) ----------

#define UI_LAYER        3               // the UI owns the graphics layer
#define UI_PALBASE      224             // its theme: the palette entries 224 .. 239 of the graphics layer

static ui_t        host_ui;
static bool        host_ui_open = false;
static bool        host_ui_pad = true;           // UI JOY: the game controllers drive the focus
static int         host_ui_theme = 0;            // UI THEME: the preset that was set last
static ui_event_t  host_ui_event;       // the current event (UI("KIND"), UI("VALUE"))

static void ui_c_box( void* ctx, int x1, int y1, int x2, int y2, int color, bool fill ) {
    (void) ctx;
    sdlscr_gfx_box( UI_LAYER, x1, y1, x2, y2, color, fill );
}

static void ui_c_pset( void* ctx, int x, int y, int color ) {
    (void) ctx;
    sdlscr_gfx_pset( UI_LAYER, x, y, color );
}

// the UI ends with the run: whatever stopped the program (END, an error, ESC) leaves no form over the text screen
static void host_ui_shutdown( void ) {
    if ( host_ui_open ) {
        ui_free( &host_ui );
        host_ui_open = false;
        sdlscr_gfx_clear( UI_LAYER, 0 );
        sdlscr_mouse_timeout( 3000 );
    }
}

// the theme preset n: the entries 224 .. 239 (the widgets) and 240 .. 255 (the syntax colors) of the graphics layer's palette. Only the UI's layer: the sprite layer
// that colors the mouse pointer is never touched.
static void host_ui_set_theme( int n ) {
    uint32_t argb[ UI_PAL_COLORS ], syn[ UI_SYN_COLORS ];
    ui_theme_preset( n, argb );
    ui_syntax_argb( n, syn );
    for ( int i = 0; i < UI_PAL_COLORS; ++i ) {
        sdlscr_palette_set( UI_LAYER, UI_PALBASE + i, argb[i] );
    }
    for ( int i = 0; i < UI_SYN_COLORS; ++i ) {
        sdlscr_palette_set( UI_LAYER, UI_PALBASE + UI_PAL_COLORS + i, syn[i] );
    }
    host_ui_theme = n >= 0 && n < UI_THEMES ? n : 0;
}

static void host_ui_start( void ) {
    host_ui_set_theme( 0 );
    sdlscr_layer_enable( UI_LAYER, true );
    sdlscr_mouse_show();
    sdlscr_mouse_timeout( 0 );                       // the pointer stays: a form is no place for a hidden pointer
    if ( host_ui_open ) {
        ui_free( &host_ui );
    }
    ui_canvas_t c = { 0, 640, 300, ui_c_box, ui_c_pset };
    ui_init( &host_ui, &c, UI_PALBASE );
    host_ui.clip_get = sdlscr_clipboard_get;
    host_ui.clip_set = sdlscr_clipboard_set;
    memset( &host_ui_event, 0, sizeof(host_ui_event) );
    host_ui_open = true;
    host_ui_pad = true;
    ui_draw( &host_ui, true );
}

// the keys typed since the last look: bytes of sdlscr_pollkey() (canonical escape sequences for the special keys) as UI keys
static int host_ui_keys( int* keys, int max ) {
    char bytes[128];
    size_t n = 0;
    int c;
    while ( n < sizeof(bytes) && ( c = sdlscr_pollkey() ) != 0 ) {
        bytes[n++] = (char) c;
    }
    int nk = 0;
    for ( size_t i = 0; i < n && nk < max; ) {
        unsigned char b = (unsigned char) bytes[i];
        if ( b == 27 ) {
            int key = 0, mods = 0;
            int used = i + 1 < n ? keyseq_parse( bytes + i, n - i, &key, &mods ) : 0;
            if ( used > 0 ) {
                static const struct { int ks, ui; } map[] = {
                    { KS_LEFT, UIKEY_LEFT }, { KS_RIGHT, UIKEY_RIGHT }, { KS_UP, UIKEY_UP }, { KS_DOWN, UIKEY_DOWN }, { KS_HOME, UIKEY_HOME },
                    { KS_END, UIKEY_END }, { KS_PGUP, UIKEY_PGUP }, { KS_PGDN, UIKEY_PGDN }, { KS_DELETE, UIKEY_DELETE }, { KS_BACKTAB, UIKEY_BACKTAB }
                };
                int modbits = ( ( mods & KSMOD_SHIFT ) != 0 ? UIKEY_SHIFT : 0 ) | ( ( mods & KSMOD_CTRL ) != 0 ? UIKEY_CTRL : 0 );
                if ( key == KS_INSERT && ( mods & KSMOD_CTRL ) != 0 ) {         // Ctrl+Insert, Shift+Insert, Shift+Delete: copy, paste, cut
                    keys[nk++] = UIKEY_CTRL | 'c';
                } else if ( key == KS_INSERT && ( mods & KSMOD_SHIFT ) != 0 ) {
                    keys[nk++] = UIKEY_CTRL | 'v';
                } else if ( key == KS_DELETE && ( mods & KSMOD_SHIFT ) != 0 ) {
                    keys[nk++] = UIKEY_CTRL | 'x';
                } else {
                    for ( size_t m = 0; m < sizeof(map) / sizeof(map[0]); ++m ) {
                        if ( map[m].ks == key ) {
                            keys[nk++] = map[m].ui | modbits;
                            break;
                        }
                    }
                }
                i += (size_t) used;
            } else {
                keys[nk++] = UIKEY_ESCAPE;
                ++i;
            }
            continue;
        }
        if ( b == 127 ) {
            keys[nk++] = UIKEY_BACKSPACE;
        } else if ( b >= 1 && b <= 26 && b != 8 && b != 9 && b != 10 && b != 13 ) {
            keys[nk++] = UIKEY_CTRL | ( 'a' + b - 1 );        // Ctrl + a letter (the multi-line editor: A C X V Z Y)
        } else if ( b == 10 ) {
            keys[nk++] = UIKEY_ENTER;
        } else {
            keys[nk++] = b;                         // TAB 9, ENTER 13, BACKSPACE 8 and the characters are the codes of ui.h
        }
        ++i;
    }
    return nk;
}

static uint32_t host_ui_now( void ) {
    struct timespec ts;
    clock_gettime( CLOCK_MONOTONIC, &ts );
    return (uint32_t)( ts.tv_sec * 1000U + (unsigned) ( ts.tv_nsec / 1000000L ) );
}

// one UI frame: the mouse, the keys and the game controllers go to the widgets, what changed is drawn, events are queued (UI UPDATE; the permission dialog)
static void host_ui_step( void ) {
    int keys[64];
    int nk = host_ui_keys( keys, 64 );
    if ( host_ui_pad && joy_count() > 0 ) {
        uint32_t b = 0;
        double lx = 0.0, ly = 0.0;
        for ( int p = 0; p < JOY_MAXPLAYERS; ++p ) {
            if ( joy_connected( p ) ) {
                b |= joy_buttons( p );
                if ( fabs( joy_axis( p, JOYA_LX ) ) > fabs( lx ) ) lx = joy_axis( p, JOYA_LX );
                if ( fabs( joy_axis( p, JOYA_LY ) ) > fabs( ly ) ) ly = joy_axis( p, JOYA_LY );
            }
        }
        nk += ui_pad_keys( &host_ui, b, lx, ly, host_ui_now(), keys + nk, 64 - nk );
    }
    ui_input( &host_ui, sdlscr_mouse_get( MOUSEV_X ), sdlscr_mouse_get( MOUSEV_Y ), sdlscr_mouse_get( MOUSEV_BUTTONS ),
        sdlscr_mouse_get( MOUSEV_WHEEL ), keys, nk, host_ui_now() );
    ui_draw( &host_ui, false );
}

static bool host_ui_op( int op, const double* a, int na, const char* s, size_t slen, uint8_t* out, size_t outsz, size_t* outlen, const char** err ) {
    (void) na;
    if ( op == GFXOP_UIOPEN ) {
        host_ui_start();
        return true;
    }
    if ( !host_ui_open ) {
        *err = "UI is not open (UI OPEN)";
        return false;
    }
    char text[ UI_TEXTMAX + 1 ];
    if ( s != 0 ) {
        size_t n = slen > UI_TEXTMAX ? UI_TEXTMAX : slen;
        memcpy( text, s, n );
        text[n] = '\0';
    } else {
        text[0] = '\0';
    }
    int id = gi( a[0], 0 );
    bool ok = true;
    switch ( op ) {
        case GFXOP_UICLOSE:
            host_ui_shutdown();
            break;
        case GFXOP_UICLEAR:
            ui_clear( &host_ui );
            ui_draw( &host_ui, true );
            break;
        case GFXOP_UIUPDATE:
            host_ui_step();
            return true;
        case GFXOP_UILABEL:     ok = ui_add( &host_ui, UIK_LABEL, id, gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 1 ), gi( a[4], 1 ), text, 0 ); break;
        case GFXOP_UIBUTTON:    ok = ui_add( &host_ui, UIK_BUTTON, id, gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 1 ), gi( a[4], 1 ), text, 0 ); break;
        case GFXOP_UICHECK:     ok = ui_add( &host_ui, UIK_CHECK, id, gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 1 ), gi( a[4], 1 ), text, 0 ); break;
        case GFXOP_UITAB:       ok = ui_add( &host_ui, UIK_TAB, id, gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 1 ), gi( a[4], 1 ), text, 0 ); break;
        case GFXOP_UIGRID: {
            int cols = gi( a[3], 1 ), rows = gi( a[4], 1 );
            ok = cols >= 1 && cols <= 160 && rows >= 1 && rows <= 80 &&
                ui_add( &host_ui, UIK_GRID, id, gi( a[1], 0 ), gi( a[2], 0 ), cols * 8 + 4, rows * 12 + 4, "", 0 ) &&
                ( ui_set_grid( &host_ui, id, cols, rows ) || ( ui_remove( &host_ui, id ), false ) );
            break;
        }
        case GFXOP_UIGRIDPUT:   ok = ui_grid_put( &host_ui, id, gi( a[1], 0 ), gi( a[2], 0 ), s != 0 ? s : "", s != 0 ? slen : 0U, gi( a[3], -1 ), gi( a[4], -1 ) ); break;
        case GFXOP_UIGRIDCLEAR: ok = ui_grid_clear( &host_ui, id, gi( a[1], -1 ), gi( a[2], -1 ) ); break;
        case GFXOP_UIRADIO:     ok = ui_add( &host_ui, UIK_RADIO, id, gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 1 ), gi( a[4], 1 ), text, gi( a[5], 0 ) ); break;
        case GFXOP_UIEDIT:      ok = ui_add( &host_ui, UIK_EDIT, id, gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 1 ), gi( a[4], 1 ), text, 0 ); break;
        case GFXOP_UICARET:     ok = ui_edit_caret( &host_ui, id, gi( a[1], 0 ) ); break;
        case GFXOP_UICOLOR:     ok = ui_set_color( &host_ui, id, gi( a[1], -1 ), gi( a[2], -2 ) ); break;
        case GFXOP_UITHEME:
            ok = id >= 0 && id < UI_THEMES;
            if ( ok ) {
                host_ui_set_theme( id );
                ui_draw( &host_ui, true );
            }
            break;
        case GFXOP_UISYNTAX:    ok = ui_set_syntax( &host_ui, id, gi( a[1], 0 ) ); break;
        case GFXOP_UISYNTAXCOLOR: ok = ui_syntax_color( &host_ui, id, gi( a[1], 0 ) ); break;
        case GFXOP_UIHILITE:    ok = ui_set_hilite( &host_ui, id, (const uint8_t*) ( s != 0 ? s : "" ), s != 0 ? slen : 0U ); break;
        case GFXOP_UITEXT:      ok = ui_add( &host_ui, UIK_TEXT, id, gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 1 ), gi( a[4], 1 ), text, 0 ); break;
        case GFXOP_UILIST:      ok = ui_add( &host_ui, UIK_LIST, id, gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 1 ), gi( a[4], 1 ), "", 0 ); break;
        case GFXOP_UIPROGRESS:  ok = ui_add( &host_ui, UIK_PROGRESS, id, gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 1 ), gi( a[4], 1 ), "", 0 ); break;
        case GFXOP_UISLIDER:    ok = ui_add( &host_ui, UIK_SLIDER, id, gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 1 ), gi( a[4], 1 ), "", gi( a[5], 0 ) ); break;
        case GFXOP_UISCROLL:    ok = ui_add( &host_ui, UIK_SCROLL, id, gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 1 ), gi( a[4], 1 ), "", gi( a[5], 0 ) ); break;
        case GFXOP_UICANVAS:
            ok = ui_add( &host_ui, UIK_CANVAS, id, gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 1 ), gi( a[4], 1 ), "", 0 ) &&
                ( ui_set_canvas( &host_ui, id, gi( a[5], 1 ), gi( a[6], 1 ) ) || ( ui_remove( &host_ui, id ), false ) );
            break;
        case GFXOP_UIPIXEL:     ok = ui_canvas_set( &host_ui, id, gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 0 ) ); break;
        case GFXOP_UIIMAGE:     ok = ui_canvas_load( &host_ui, id, (const uint8_t*) s, slen ); break;
        case GFXOP_UIGETIMAGE:  ok = ui_canvas_save( &host_ui, id, out, outsz, outlen ); break;
        case GFXOP_UIWINDOW:    ok = ui_add( &host_ui, UIK_PANEL, id, gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 1 ), gi( a[4], 1 ), text, 1 ); break;
        case GFXOP_UIMOVE:      ok = ui_move( &host_ui, id, gi( a[1], 0 ), gi( a[2], 0 ) ); break;
        case GFXOP_UIRAISE:     ok = ui_raise( &host_ui, id ); break;
        case GFXOP_UIJOY:       host_ui_pad = a[0] != 0.0; break;
        case GFXOP_UIPAGE:      ok = ui_set_page( &host_ui, id, gi( a[1], 1 ) ); break;
        case GFXOP_UIPANEL:     ok = ui_add( &host_ui, UIK_PANEL, id, gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 1 ), gi( a[4], 1 ), text, 0 ); break;
        case GFXOP_UIREMOVE:    ok = ui_remove( &host_ui, id ); break;
        case GFXOP_UICAPTION:   ok = ui_set_text( &host_ui, id, text ); break;
        case GFXOP_UIVALUE:     ok = ui_set_value( &host_ui, id, gi( a[1], 0 ) ); break;
        case GFXOP_UIRANGE:     ok = ui_set_range( &host_ui, id, gi( a[1], 0 ), gi( a[2], 0 ) ); break;
        case GFXOP_UIENABLE:    ok = ui_set_enabled( &host_ui, id, a[1] != 0.0 ); break;
        case GFXOP_UISHOW:      ok = ui_set_visible( &host_ui, id, a[1] != 0.0 ); break;
        case GFXOP_UIFOCUS:     ok = ui_set_focus( &host_ui, id ); break;
        case GFXOP_UIITEM:      ok = ui_list_add( &host_ui, id, text ); break;
        case GFXOP_UICLEARLIST: ok = ui_list_clear( &host_ui, id ); break;
        case GFXOP_UIMODAL:     ok = ui_set_modal( &host_ui, id ); break;
        case GFXOP_UIPOPUP:     ok = ui_popup( &host_ui, id, gi( a[1], 0 ), gi( a[2], 0 ) ); break;
        case GFXOP_UIGETTEXT: {
            const char* t = ui_get_text( &host_ui, id );
            if ( t == 0 ) {
                ok = false;
                break;
            }
            size_t n = strlen( t );
            if ( n > outsz ) {
                n = outsz;
            }
            memcpy( out, t, n );
            *outlen = n;
            break;
        }
        case GFXOP_UIITEMTEXT: {
            const char* t = ui_list_get( &host_ui, id, gi( a[1], -1 ) );
            if ( t == 0 ) {
                ok = false;
                break;
            }
            size_t n = strlen( t );
            if ( n > outsz ) {
                n = outsz;
            }
            memcpy( out, t, n );
            *outlen = n;
            break;
        }
        default:
            ok = false;
            break;
    }
    if ( !ok ) {
        *err = "Illegal UI argument (the id, the kind of widget or the room)";
        return false;
    }
    if ( op >= GFXOP_UILABEL && op != GFXOP_UIGETTEXT && op != GFXOP_UIITEMTEXT ) {
        // (the widgets are drawn by UI UPDATE; a program that never updates sees nothing: draw once so that a form shows at once)
    }
    return true;
}

static bool host_ui_query( int q, const double* a, double* result ) {
    if ( q == GFXQ_UIOPEN ) {
        *result = host_ui_open ? -1.0 : 0.0;
        return true;
    }
    if ( q == GFXQ_UIEVENTS ) {
        *result = ui_event_count();
        return true;
    }
    if ( !host_ui_open ) {
        *result = 0.0;
        return true;
    }
    switch ( q ) {
        case GFXQ_UIEVENT: {
            ui_event_t e;
            if ( ui_next_event( &host_ui, &e ) ) {
                host_ui_event = e;
                *result = e.id;
            } else {
                *result = 0.0;
            }
            break;
        }
        case GFXQ_UIKIND:   *result = host_ui_event.kind; break;
        case GFXQ_UIVALUE:  *result = host_ui_event.value; break;
        case GFXQ_UIGET: {
            int v = 0;
            *result = ui_get_value( &host_ui, gi( a[0], 0 ), &v ) ? v : 0;
            break;
        }
        case GFXQ_UICOUNT: {
            ui_widget_t* w = ui_find( &host_ui, gi( a[0], 0 ) );
            *result = w != 0 && w->kind == UIK_LIST ? w->nitems : 0;
            break;
        }
        case GFXQ_UIFOCUS:  *result = host_ui.focus; break;
        case GFXQ_UITHEME:  *result = host_ui_theme; break;
        case GFXQ_UISYNTAX: *result = ui_get_syntax( &host_ui, gi( a[0], 0 ) ); break;
        case GFXQ_UICOLOR:  *result = ui_get_color( &host_ui, gi( a[0], 0 ), gi( a[1], 0 ) ); break;
        case GFXQ_UISYNTAXCOLOR: { int k = gi( a[0], 0 ); *result = k >= 0 && k < UI_SYN_COLORS ? host_ui.syncolor[k] : -1; break; }
        case GFXQ_UICARET:  *result = ui_edit_query( &host_ui, gi( a[0], 0 ), 0 ); break;
        case GFXQ_UILINE:   *result = ui_edit_query( &host_ui, gi( a[0], 0 ), 1 ); break;
        case GFXQ_UICOLUMN: *result = ui_edit_query( &host_ui, gi( a[0], 0 ), 2 ); break;
        case GFXQ_UISELECTED: *result = ui_edit_query( &host_ui, gi( a[0], 0 ), 3 ); break;
        case GFXQ_UILINES:  *result = ui_edit_query( &host_ui, gi( a[0], 0 ), 4 ); break;
        case GFXQ_UIPIXEL:  *result = ui_canvas_get( &host_ui, gi( a[0], 0 ), gi( a[1], 0 ), gi( a[2], 0 ) ); break;
        default:            return false;
    }
    return true;
}

// -- picture files (BMP): GFX LOAD / SAVE, SPRITE / TILE LOAD / SAVE, GFX PALLOAD / PALSAVE (gfxfile.c) ----------------------------------------

static uint32_t ff_palget( void* ud, int layer, int i ) { (void) ud; return sdlscr_palette_get( layer, i ); }
static void ff_palset( void* ud, int layer, int i, uint32_t argb ) { (void) ud; sdlscr_palette_set( layer, i, argb ); }
static int ff_point( void* ud, int layer, int x, int y ) { (void) ud; return sdlscr_gfx_point( layer, x, y ); }
static void ff_pset( void* ud, int layer, int x, int y, int c ) { (void) ud; sdlscr_gfx_pset( layer, x, y, c ); }
static int ff_palusable( void* ud, int layer ) { (void) ud; return sdlscr_palette_usable( layer ); }
static bool ff_getcell( void* ud, int kind, int n, uint8_t* out ) {
    (void) ud;
    return kind == GFXFILE_SPRITE ? sdlscr_sprite_getmap( n, out ) : sdlscr_tile_getimage( n, out );
}
static void ff_putcell( void* ud, int kind, int n, const uint8_t* data ) {
    (void) ud;
    if ( kind == GFXFILE_SPRITE ) sdlscr_writesprite( n, data ); else sdlscr_writetile( n, data );
}

static const gfxfile_host_t ff_host = { 0, ff_palget, ff_palset, ff_point, ff_pset, ff_getcell, ff_putcell, ff_palusable };

// a file name for a picture: ".bmp" is added if the last part has no extension
static bool ff_name( const char* s, size_t slen, char* buf, size_t bufsz, const char** err ) {
    if ( strlen( s ) != slen || slen == 0 || slen + 5 > bufsz ) {
        *err = "Illegal argument (file name)";
        return false;
    }
    memcpy( buf, s, slen + 1 );
    const char* base = strrchr( buf, '/' );
    base = base ? base + 1 : buf;
    const char* colon = strrchr( base, ':' );
    if ( colon ) base = colon + 1;
    if ( strchr( base, '.' ) == 0 && *base != 0 ) {
        strcat( buf, ".bmp" );
    }
    return true;
}

static bool host_m3d_get( void );
static m3d_t* host_m3d;
static bool host_picture_op( int op, const double* a, const char* s, size_t slen, const char** err ) {
    static char errbuf[160];
    char name[1100];
    if ( !ff_name( s, slen, name, sizeof(name), err ) ) {
        return false;
    }
    const char* ioerr = 0;
    bool ok;
    uint8_t* data = 0; size_t len = 0;
    int mode = sdlscr_gfx_getmode();
    bool saving = op == GFXOP_GFXSAVE || op == GFXOP_PALSAVE || op == GFXOP_SPRSAVE || op == GFXOP_TILESAVE;
    if ( !saving ) {
        if ( !iodev_read_all( name, repl.vm.addrcur, &data, &len, &ioerr ) ) {
            snprintf( errbuf, sizeof(errbuf), "%s", ioerr ? ioerr : "File not found" );
            *err = errbuf;
            return false;
        }
    }
    const char* ferr = "Illegal argument";
    int t = sdlscr_gfx_target();
    sdlscr_gfx_setmode( GFXM_SET );
    switch ( op ) {
        case GFXOP_GFXLOAD:
            ok = gfxfile_load_layer( &ff_host, t, data, len, gi( a[0], 0 ), gi( a[1], 0 ), a[2] > -1.0e8, &ferr );
            break;
        case GFXOP_PALLOAD:
            ok = gfxfile_load_palette( &ff_host, gi( a[0], 0 ), data, len, &ferr );
            break;
        case GFXOP_M3DTEXLOAD: {        // the file as a GRAB block into picture a[0], matched to the palette of the target layer
            uint8_t* pic = 0; size_t plen = 0;
            ok = gfxfile_make_picture( &ff_host, t, data, len, a[1] > -1.0e8, &pic, &plen, &ferr );
            if ( ok ) {
                double na[1] = { a[0] };
                ok = host_m3d_get() && m3d_op( host_m3d, GFXOP_M3DTEXTURE, na, 1, (const char*) pic, plen, &ferr );
            }
            free( pic );
            break;
        }
        case GFXOP_SPRLOAD: case GFXOP_TILELOAD:
            ok = gfxfile_load_cells( &ff_host, op == GFXOP_SPRLOAD ? GFXFILE_SPRITE : GFXFILE_TILE, gi( a[0], 0 ), gi( a[1], -1 ), data, len,
                a[2] > -1.0e8, &ferr );
            break;
        case GFXOP_GFXSAVE: {
            bool all = a[0] < -1.0e8 && a[1] < -1.0e8 && a[2] < -1.0e8 && a[3] < -1.0e8;
            bool none = a[0] < -1.0e8 || a[1] < -1.0e8 || a[2] < -1.0e8 || a[3] < -1.0e8;
            if ( !all && none ) {
                ok = false;
            } else {
                ok = gfxfile_save_layer( &ff_host, t, gi( a[0], 0 ), gi( a[1], 0 ), gi( a[2], GFXFILE_LW - 1 ), gi( a[3], GFXFILE_LH - 1 ), &data, &len, &ferr );
            }
            break;
        }
        case GFXOP_PALSAVE:
            ok = gfxfile_save_palette( &ff_host, gi( a[0], 0 ), &data, &len, &ferr );
            break;
        default:        // SPRITE SAVE / TILE SAVE
            ok = gfxfile_save_cells( &ff_host, op == GFXOP_SPRSAVE ? GFXFILE_SPRITE : GFXFILE_TILE, gi( a[0], 0 ), gi( a[1], 1 ), gi( a[2], 0 ),
                &data, &len, &ferr );
            break;
    }
    sdlscr_gfx_setmode( mode );
    if ( ok && saving && !iodev_write_all( name, repl.vm.addrcur, data, len, &ioerr ) ) {
        snprintf( errbuf, sizeof(errbuf), "%s", ioerr ? ioerr : "Cannot write the file" );
        ferr = errbuf;
        ok = false;
    }
    free( data );
    if ( !ok ) {
        snprintf( errbuf, sizeof(errbuf), "%s", ferr );
        *err = errbuf;
    }
    return ok;
}

// SCREENSHOT [file$]: the picture of the composed layers as a 24 bit BMP (shot.h): the compose thread makes it (avcomp.h), this thread writes it through the I/O layer
// (so the policy, drivers and the default extension work as for GFX SAVE); no name: shot-YYYYMMDD-HHMMSS-n.bmp in the current directory
// -- the 3D sector renderer (w3d.h) ---------------------------------------------------------------

static w3d_t* host_w3d;

static void host_w3d_free( void ) {
    w3d_free( host_w3d );
    host_w3d = 0;
}

static bool host_w3d_op( int op, const double* a, int na, const char* s, size_t slen, const char** err ) {
    if ( host_w3d == 0 ) {
        host_w3d = w3d_new();
        if ( host_w3d == 0 ) {
            *err = "Out of memory";
            return false;
        }
        atexit( host_w3d_free );
    }
    int t = sdlscr_gfx_target();
    if ( op == GFXOP_W3DCOLORMAP ) {
        uint32_t pal[256];
        for ( int i=0; i < 256; ++i ) {
            pal[i] = sdlscr_palette_get( t, i );
        }
        w3d_colormap( host_w3d, pal );
        return true;
    }
    if ( op == GFXOP_W3DRENDER ) {
        const uint8_t* fb = w3d_render( host_w3d );
        if ( fb != 0 ) {
            int x, y, w, h, scale, bw, bh;
            w3d_getview( host_w3d, &x, &y, &w, &h, &scale, &bw, &bh );
            sdlscr_gfx_putbuf( t, x, y, fb, bw, bh, scale );
        }
        return true;
    }
    if ( op == GFXOP_W3DWORLD ) {
        return w3dworld_load( host_w3d, jsonops_root(), err );
    }
    return w3d_op( host_w3d, op, a, na, s, slen, err );
}

static bool host_w3d_query( int q, const double* a, int na, double* result ) {
    if ( host_w3d == 0 ) {
        host_w3d = w3d_new();
        if ( host_w3d == 0 ) {
            return false;
        }
        atexit( host_w3d_free );
    }
    return w3d_query( host_w3d, q, a, na, result );
}

// -- the 3D mesh renderer (m3d.h) -------------------------------------------------------------------


static void host_m3d_free( void ) {
    m3d_free( host_m3d );
    host_m3d = 0;
}

static bool host_m3d_get( void ) {
    if ( host_m3d == 0 ) {
        host_m3d = m3d_new();
        if ( host_m3d != 0 ) {
            m3d_set_hardware( host_m3d, m3d_gl_renderer() );
            atexit( host_m3d_free );
        }
    }
    return host_m3d != 0;
}

// ENGINE1999_PALLOG=file: a line for what the 3D renderer is given as its palette (the green nose and ears of 1987 are a wrong color of the palette entry 249): when the program asks for the
// color map or renders (the first 12 renders, and each one where entry 249 of the target layer changed or a target layer is seen for the first time), the time, the target layer, the renderer, a checksum of the target
// layer's palette and the entries 248 .. 251 of the layers 0, 3, 4 and the target, as ARGB hex
// -- ENGINE1999_RENDERLOG=file: the time of M3D RENDER ----------------------------------------------------------------------------------------------------------------
// (written when the program ends: the renderer, how often it ran, and for the picture's making (render) and its putting on the screen (put) the mean, the largest and the
// mean of the slowest tenth in ms; the hardware renderer adds its phases: draw calls, resolve + ReadPixels, conversion)
typedef struct { long n; double sum, max; double* all; } rlog_stat_t;
static rlog_stat_t rlog_st[8];
static int rlog_hw = -1;
static bool rlog_on = false, rlog_init = false;
static long rlog_cap = 0;

static double rlog_now( void ) {
    struct timespec ts;
    clock_gettime( CLOCK_MONOTONIC, &ts );
    return (double) ts.tv_sec * 1000.0 + (double) ts.tv_nsec * 1.0e-6;
}

static int rlog_cmp( const void* a, const void* b ) {
    double x = *(const double*) a, y = *(const double*) b;
    return x < y ? -1 : x > y ? 1 : 0;
}

static void rlog_write( void ) {
    const char* fn = getenv( "ENGINE1999_RENDERLOG" );
    FILE* f = fn != 0 ? fopen( fn, "w" ) : 0;
    if ( f == 0 ) { return; }
    static const char* names[8] = { "render (make the picture)", "put (onto the screen)", "hw: setup + draw calls", "hw: resolve + ReadPixels", "hw: conversion to ARGB", "hw: vertex buffer building", "hw: buffers built (count)", "hw: draw calls (count)" };
    fprintf( f, "renderer: %s, M3D RENDER calls: %ld\n", rlog_hw == 1 ? "hardware" : "software", rlog_st[0].n );
    fprintf( f, "ms:  mean  largest  mean of the slowest tenth\n" );
    for ( int k=0; k < 8; ++k ) {
        rlog_stat_t* s = &rlog_st[k];
        if ( s->n == 0 ) { continue; }
        qsort( s->all, (size_t) s->n, sizeof(double), rlog_cmp );
        long from = s->n - s->n / 10 - 1;
        if ( from < 0 ) { from = 0; }
        double top = 0.0;
        for ( long i=from; i < s->n; ++i ) { top += s->all[i]; }
        fprintf( f, "%-28s %7.2f %7.2f %7.2f\n", names[k], s->sum / (double) s->n, s->max, top / (double)( s->n - from ) );
    }
    fclose( f );
}

static void rlog_one( int k, double ms ) {
    rlog_stat_t* s = &rlog_st[k];
    if ( s->n >= rlog_cap ) { return; }
    s->all[s->n++] = ms;
    s->sum += ms;
    if ( ms > s->max ) { s->max = ms; }
}

static void rlog_add( int hw, double render, double put ) {
    if ( !rlog_init ) {
        rlog_init = true;
        if ( getenv( "ENGINE1999_RENDERLOG" ) != 0 ) {
            rlog_cap = 200000;
            rlog_on = true;
            for ( int k=0; k < 8; ++k ) {
                rlog_st[k].all = (double*) calloc( (size_t) rlog_cap, sizeof(double) );
                if ( rlog_st[k].all == 0 ) { rlog_on = false; }
            }
            if ( rlog_on ) { atexit( rlog_write ); }
        }
    }
    if ( !rlog_on ) { return; }
    rlog_hw = hw;
    rlog_one( 0, render );
    rlog_one( 1, put );
    if ( hw ) {
        rlog_one( 2, m3dgl_ms[0] ); rlog_one( 3, m3dgl_ms[1] ); rlog_one( 4, m3dgl_ms[2] );
        rlog_one( 5, m3dgl_ms[3] ); rlog_one( 6, m3dgl_ms[4] ); rlog_one( 7, m3dgl_ms[5] );
    }
}

static void host_palog( const char* what, int t, bool every ) {
    static const char* path = 0;
    static bool known = false;
    static int nrend = 0;
    static uint32_t last249[8];
    static bool seen[8];
    if ( !known ) {
        path = getenv( "ENGINE1999_PALLOG" );
        if ( path != 0 && path[0] == 0 ) { path = 0; }
        known = true;
    }
    if ( path == 0 ) { return; }
    uint32_t cur = sdlscr_palette_get( t, 249 );
    int ti = t >= 0 && t < 8 ? t : 0;
    bool log = every || nrend < 12 || !seen[ti] || cur != last249[ti];
    if ( !every ) { ++nrend; }
    last249[ti] = cur; seen[ti] = true;
    if ( !log ) { return; }
    FILE* f = fopen( path, "a" );
    if ( f == 0 ) { return; }
    struct timespec ts;
    clock_gettime( CLOCK_MONOTONIC, &ts );
    uint32_t sum = 2166136261U;
    for ( int i=0; i < 256; ++i ) { sum = ( sum ^ sdlscr_palette_get( t, i ) ) * 16777619U; }
    fprintf( f, "%ld.%03ld %s target %d %s sum %08x", (long) ts.tv_sec % 100000, ts.tv_nsec / 1000000, what, t, m3d_is_argb( host_m3d ) ? "hardware" : "software", sum );
    const int ls[4] = { 0, 3, 4, t };
    for ( int k = 0; k < 4; ++k ) {
        fprintf( f, " | L%d", ls[k] );
        for ( int i = 248; i <= 251; ++i ) { fprintf( f, " %08x", sdlscr_palette_get( ls[k], i ) ); }
    }
    fprintf( f, "\n" );
    fclose( f );
}

static bool host_m3d_op( int op, const double* a, int na, const char* s, size_t slen, const char** err ) {
    if ( !host_m3d_get() ) {
        *err = "Out of memory";
        return false;
    }
    int t = sdlscr_gfx_target();
    if ( op == GFXOP_M3DHIDE ) {                            // 2D screens between 3D frames: the 3D layer must not show through (it sits just below the layer it was drawn for)
        sdlscr_3d_hide();
        m3d_invalidate( host_m3d );                          // and what the renderer keeps (palette, meshes, pictures) is made again from the model before the next 3D frame
        return true;
    }
    if ( op == GFXOP_M3DCOLORMAP ) {
        host_palog( "colormap", t, true );
        uint32_t pal[256];
        for ( int i=0; i < 256; ++i ) {
            pal[i] = sdlscr_palette_get( t, i );
        }
        m3d_colormap( host_m3d, pal );
        return true;
    }
    if ( op == GFXOP_M3DMINIMAP ) {                         // checked by the engine, drawn here onto the target layer
        if ( !m3d_op( host_m3d, op, a, na, s, slen, err ) ) {
            return false;
        }
        int w = (int) floor( a[2] + 0.5 ), h = (int) floor( a[3] + 0.5 );
        uint8_t* px = (uint8_t*) malloc( (size_t) w * (size_t) h );
        if ( px == 0 ) {
            *err = "Out of memory";
            return false;
        }
        uint32_t pal[256];
        for ( int i=0; i < 256; ++i ) {
            pal[i] = sdlscr_palette_get( t, i );
        }
        bool ok = m3d_minimap( host_m3d, pal, w, h, a[4], a[5], a[6], a[7] < -1.0e8 ? -1.0e9 : a[7], px );
        int mode = sdlscr_gfx_getmode();
        sdlscr_gfx_setmode( GFXM_SET );
        for ( int j=0; ok && j < h; ++j ) {
            for ( int i=0; i < w; ++i ) {
                sdlscr_gfx_pset( t, (int) floor( a[0] + 0.5 ) + i, (int) floor( a[1] + 0.5 ) + j, px[ (size_t) j * (size_t) w + (size_t) i ] );
            }
        }
        sdlscr_gfx_setmode( mode );
        free( px );
        if ( !ok ) {
            *err = "Illegal argument";
        }
        return ok;
    }
    if ( op == GFXOP_M3DRENDER ) {
        host_palog( "render", t, false );
        int x, y, w, h, scale, bw, bh;
        m3d_getview( host_m3d, &x, &y, &w, &h, &scale, &bw, &bh );
        if ( m3d_is_argb( host_m3d ) ) {                // the hardware renderer: its own 32 bit layer, below the target layer
            // it looks the colors up in the target layer's palette as it is now (M3D COLORMAP is not needed; a palette fade shows at once)
            static uint32_t lastpal[256];
            static bool havelast = false;
            uint32_t pal[256];
            for ( int i=0; i < 256; ++i ) {
                pal[i] = sdlscr_palette_get( t, i );
            }
            if ( !havelast || memcmp( pal, lastpal, sizeof(pal) ) != 0 ) {
                m3d_colormap( host_m3d, pal );
                memcpy( lastpal, pal, sizeof(pal) );
                havelast = true;
            }
            double tr0 = rlog_now();
            const uint32_t* px = m3d_render32( host_m3d );
            double tr1 = rlog_now();
            if ( px != 0 ) {
                sdlscr_3d_put( x, y, px, bw, bh, scale );
            }
            rlog_add( 1, tr1 - tr0, rlog_now() - tr1 );
        } else {
            double tr0 = rlog_now();
            const uint8_t* fb = m3d_render( host_m3d );
            double tr1 = rlog_now();
            if ( fb != 0 ) {
                sdlscr_gfx_putbuf( t, x, y, fb, bw, bh, scale );
            }
            rlog_add( 0, tr1 - tr0, rlog_now() - tr1 );
        }
        return true;
    }
    if ( op == GFXOP_M3DSOFTWARE ) {
        bool ok = m3d_op( host_m3d, op, a, na, s, slen, err );
        if ( ok ) {
            sdlscr_3d_hide();
        }
        return ok;
    }
    if ( op == GFXOP_M3DWORLD ) {
        return m3dworld_load( host_m3d, jsonops_root(), err );
    }
    return m3d_op( host_m3d, op, a, na, s, slen, err );
}

static bool host_gfx_op( void* usrdata, int op, const double* a, int na, const char* s, size_t slen, uint8_t* out, size_t outsz,
    size_t* outlen, const char** err ) {
    (void) usrdata; (void) na;
    int t = sdlscr_gfx_target();
    if ( op == GFXOP_ASSERT ) {                 // (roadmap item 104)
        assertlog_check( a[0] != 0.0, repl.vm.line != LINENO_NONE ? (int) repl.vm.line : -1, s, slen );
        return true;
    }
    if ( GFXOP_IS_W3D( op ) ) {
        return host_w3d_op( op, a, na, s, slen, err );
    }
    if ( op == GFXOP_M3DTEXLOAD ) {
        return host_picture_op( op, a, s, slen, err );
    }
    if ( GFXOP_IS_M3D( op ) ) {
        return host_m3d_op( op, a, na, s, slen, err );
    }
    if ( GFXOP_IS_JSON( op ) ) {
        return jsonops_run( op, a, na, s, slen, out, outsz, outlen, repl.vm.addrcur, err );
    }
    if ( ( op >= GFXOP_UIOPEN && op <= GFXOP_UICARET ) || ( op >= GFXOP_UICOLOR && op <= GFXOP_UITAB ) || ( op >= GFXOP_UIGRID && op <= GFXOP_UIGRIDCLEAR ) ) {
        return host_ui_op( op, a, na, s, slen, out, outsz, outlen, err );
    }
    switch ( op ) {
        case GFXOP_GFXLOAD: case GFXOP_GFXSAVE: case GFXOP_PALLOAD: case GFXOP_PALSAVE:
        case GFXOP_SPRLOAD: case GFXOP_SPRSAVE: case GFXOP_TILELOAD: case GFXOP_TILESAVE:
            return host_picture_op( op, a, s, slen, err );
        case GFXOP_TXTDUMP:     return avstmt_dump_text( s, slen, repl.vm.addrcur, err );       // (roadmap item 103)
        case GFXOP_GFXDUMP: {
            size_t jl = 0;
            char* js = sdldump_gfx( &jl );
            if ( js == 0 ) {
                *err = "Out of memory";
                return false;
            }
            bool jok = avstmt_dump_write( s, slen, repl.vm.addrcur, js, jl, err );
            free( js );
            return jok;
        }
        case GFXOP_SCREENSHOT:  return avstmt_screenshot( s, slen, repl.vm.addrcur, err );      // (avstmt.h: shared with the console host)
        case GFXOP_CAPBEGIN: case GFXOP_CAPEND: case GFXOP_CAPFORMAT:
            return avstmt_capture( op, (int) a[0], s, slen, repl.vm.addrcur, err );
        case GFXOP_LAYER:       sdlscr_layer_enable( gi( a[0], 0 ), a[1] != 0.0 ); break;
        case GFXOP_PRIORITY:    sdlscr_layer_setpriority( gi( a[0], 0 ), gi( a[1], 0 ) ); break;
        case GFXOP_PALETTE:     sdlscr_palette_setx( gi( a[0], 0 ), gi( a[1], 0 ), (uint32_t)(int64_t) a[2], a[3] > -1.0e8 ); break;
        case GFXOP_PALNAME:
            if ( !sdlscr_palette_setbyname( gi( a[0], 0 ), gi( a[1], 0 ), s, a[2] > -1.0e8 ) ) {
                *err = "Unknown color name";
                return false;
            }
            break;
        case GFXOP_PALRESET:    sdlscr_palette_reset( gi( a[0], -1 ) ); break;
        case GFXOP_BACKDROP:    sdlscr_setbackdrop( (uint32_t)(int64_t) a[0] ); break;
        case GFXOP_TARGET:      sdlscr_gfx_settarget( gi( a[0], 3 ) ); break;
        case GFXOP_PEN:         sdlscr_gfx_setpen( gi( a[0], 1 ) ); break;
        case GFXOP_MODE:        sdlscr_gfx_setmode( gi( a[0], GFXM_SET ) ); break;
        case GFXOP_CLEAR:       sdlscr_gfx_clear( t, gi( a[0], 0 ) ); break;
        case GFXOP_PSET:        sdlscr_gfx_pset( t, gi( a[0], 0 ), gi( a[1], 0 ), gi( a[2], -1 ) ); break;
        case GFXOP_LINE: {
            int style = gi( a[5], 0 ) + ( a[5] < -1.0e8 ? 0 : 1 );      // none 0, B 1, BF 2
            if ( style == 0 ) {
                sdlscr_gfx_line( t, gi( a[0], 0 ), gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 0 ), gi( a[4], -1 ) );
            } else {
                sdlscr_gfx_box( t, gi( a[0], 0 ), gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 0 ), gi( a[4], -1 ), style == 2 );
            }
            break;
        }
        case GFXOP_CIRCLE:
            sdlscr_gfx_circle( t, gi( a[0], 0 ), gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], -1 ), gi( a[4], -1 ), gi( a[5], -1 ),
                a[6] < -1.0e8 ? 1.0 : a[6] );
            break;
        case GFXOP_PAINT:       sdlscr_gfx_paint( t, gi( a[0], 0 ), gi( a[1], 0 ), gi( a[2], -1 ), gi( a[3], -1 ) ); break;
        case GFXOP_RADIUS:      sdlscr_gfx_radius( t, gi( a[0], 0 ), gi( a[1], 0 ), gi( a[2], 0 ), a[3], gi( a[4], -1 ) ); break;
        case GFXOP_GRAB: {
            size_t need = sdlscr_gfx_grab( t, gi( a[0], 0 ), gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 0 ), out, outsz );
            if ( need == 0 || need > outsz ) {
                *err = "String too long";
                return false;
            }
            *outlen = need;
            break;
        }
        case GFXOP_BLIT:
            if ( !sdlscr_gfx_blit( t, (const uint8_t*) s, slen, gi( a[0], 0 ), gi( a[1], 0 ), a[2] > -1.0e8 ) ) {
                *err = "Bad block";
                return false;
            }
            break;
        case GFXOP_TEXT:        sdlscr_gfx_text( t, gi( a[0], 0 ), gi( a[1], 0 ), s, slen, gi( a[2], -1 ), gi( a[3], 1 ), gi( a[4], 1 ) ); break;
        case GFXOP_DRAW: {
            static char msg[96];
            if ( !sdlscr_gfx_draw( t, s, slen, msg, sizeof(msg) ) ) {
                *err = msg;
                return false;
            }
            break;
        }
        case GFXOP_VSYNC:       sdlscr_vsync(); break;
        case GFXOP_RESET:       sdlscr_gfx_reset( a[0] > -1.0e8 ); break;
        case GFXOP_TXTFILL:     sdlscr_text_fill( gi( a[0], 0 ), gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 0 ), gi( a[4], -1 ), gi( a[5], -1 ), gi( a[6], -1 ) ); break;
        case GFXOP_TXTCOPY:     sdlscr_text_copy( gi( a[0], 0 ), gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 0 ), gi( a[4], 0 ), gi( a[5], 0 ) ); break;
        case GFXOP_TXTINVERT:   sdlscr_text_invert( gi( a[0], 0 ), gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 0 ) ); break;
        case GFXOP_TXTSAVE:
            *outlen = sdlscr_text_save( out, outsz );
            break;
        case GFXOP_TXTLOAD:     sdlscr_text_restore( (const uint8_t*) s, slen ); break;
        case GFXOP_CLS:         sdlscr_text_clear(); break;
        case GFXOP_LOCATE:      sdlscr_locate( gi( a[0], 0 ), gi( a[1], 0 ) ); break;
        case GFXOP_HTAB: case GFXOP_VTAB: {
            int cx = 0, cy = 0;
            sdlscr_gettextcursor( &cx, &cy );
            if ( op == GFXOP_HTAB ) {
                sdlscr_locate( gi( a[0], 0 ), cy );
            } else {
                sdlscr_locate( cx, gi( a[0], 0 ) );
            }
            break;
        }
        case GFXOP_COLOR:       sdlscr_text_setcolors( gi( a[1], -1 ), gi( a[0], -1 ) ); break;
        case GFXOP_SYMBOL:      sdlscr_text_defchar( gi( a[0], 0 ), (const uint8_t*) s ); break;
        case GFXOP_TILEDEF:     sdlscr_writetile( gi( a[0], 0 ), (const uint8_t*) s ); break;
        case GFXOP_TILEGET:
            sdlscr_tile_getimage( gi( a[0], 0 ), out );
            *outlen = TILE_WIDTH * TILE_HEIGHT;
            break;
        case GFXOP_TILESET:     sdlscr_tile_setcell( gi( a[0], 0 ), gi( a[1], 0 ), gi( a[2], 0 ) ); break;
        case GFXOP_TILEFILL:    sdlscr_tile_setcells( (const uint8_t*) s, slen ); break;
        case GFXOP_TILESCROLL:  sdlscr_scrolltiles( ( gi( a[0], 0 ) % TILE_WIDTH + TILE_WIDTH ) % TILE_WIDTH,
                                    ( gi( a[1], 0 ) % TILE_HEIGHT + TILE_HEIGHT ) % TILE_HEIGHT ); break;
        case GFXOP_MOUSESHOW:   sdlscr_mouse_show(); break;
        case GFXOP_MOUSEHIDE:   sdlscr_mouse_hide(); break;
        case GFXOP_MOUSEPOS:    sdlscr_mouse_pos( gi( a[0], 0 ), gi( a[1], 0 ) ); break;
        case GFXOP_MOUSESHAPE:  sdlscr_mouse_shape( gi( a[0], 0 ) ); break;
        case GFXOP_MOUSETMO:    sdlscr_mouse_timeout( (int)( a[0] * 1000.0 + 0.5 ) ); break;
        case GFXOP_SPRDEF:      sdlscr_writesprite( gi( a[0], 0 ), (const uint8_t*) s ); break;
        case GFXOP_SPRGET:
            sdlscr_sprite_getmap( gi( a[0], 0 ), out );
            *outlen = SPRITE_WIDTH * SPRITE_HEIGHT;
            break;
        case GFXOP_SPRSEQ:      sdlscr_spriteanimdata( gi( a[0], 0 ), (const uint8_t*) s, slen ); break;
        case GFXOP_SPRON:       sdlscr_showsprite( gi( a[0], 0 ), true ); break;
        case GFXOP_SPROFF:      sdlscr_showsprite( gi( a[0], 0 ), false ); break;
        case GFXOP_SPRPRIO:     sdlscr_spriteprio( gi( a[0], 0 ), gi( a[1], 0 ) ); break;
        case GFXOP_SPRIMAGE:    sdlscr_sprite_setimage( gi( a[0], 0 ), gi( a[1], 0 ) ); break;
        case GFXOP_SPRANIM:     sdlscr_spriteanimcfg( gi( a[0], 0 ), gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 0 ) ); break;
        case GFXOP_SPRMOVETO:   sdlscr_sprite_moveto( gi( a[0], 0 ), gi( a[1], 0 ), gi( a[2], 0 ), gi( a[3], 0 ) ); break;
        case GFXOP_SPRCOLL: {
            bool on = a[1] != 0.0;
            sdlscr_sprite_setcollide( gi( a[0], 0 ), on, on && a[2] > -1.0e8 );
            break;
        }
        case GFXOP_SPRPATH: {
            static char patherr[96];
            if ( !sdlscr_sprite_setpath( gi( a[0], 0 ), s, slen, patherr, sizeof(patherr) ) ) {
                *err = patherr;
                return false;
            }
            break;
        }
        case GFXOP_SPRSIZE:
            if ( !sdlscr_sprite_setsize( gi( a[0], 0 ), gi( a[1], 1 ), gi( a[2], 1 ) ) ) {
                *err = "Illegal argument (the sprites of the group do not fit or belong to another group)";
                return false;
            }
            break;
        case GFXOP_SPRMOVE:
            sdlscr_movesprite( gi( a[0], 0 ), gi( a[1], 0 ), gi( a[2], 0 ) );
            if ( a[3] > -1.0e8 ) {
                sdlscr_sprite_setimage( gi( a[0], 0 ), gi( a[3], 0 ) );
            }
            break;
        default:
            *err = "Unknown graphics operation";
            return false;
    }
    return true;
}

static bool host_gfx_query( void* usrdata, int q, const double* a, int na, double* result ) {
    (void) usrdata; (void) na;
    int x = 0, y = 0, w = 0, h = 0, bg = 0, fg = 0;
    *result = 0.0;
    if ( q >= GFXQ_M3DFIRST && q <= GFXQ_M3DLAST ) {
        return host_m3d_get() && m3d_query( host_m3d, q, a, na, result );
    }
    if ( q >= GFXQ_W3DFIRST && q <= GFXQ_W3DLAST ) {
        return host_w3d_query( q, a, na, result );
    }
    switch ( q ) {
        case GFXQ_POINT:        *result = sdlscr_gfx_point( sdlscr_gfx_target(), gi( a[0], 0 ), gi( a[1], 0 ) ); break;
        case GFXQ_FRAME:        *result = (double) sdlscr_getframecnt(); break;
        case GFXQ_PIXEL: {                      // (roadmap item 105: tests read the composed picture, not a layer's palette index)
            int px = gi( a[0], -1 ), py = gi( a[1], -1 ), pw = 0, ph = 0;
            size_t pcap = (size_t) SHOT_MAXW * (size_t) SHOT_MAXH;
            uint32_t* ppix = (uint32_t*) malloc( sizeof(uint32_t) * pcap );
            *result = -1;
            if ( ppix != 0 ) {
                if ( shot_grab_size( ppix, pcap, &pw, &ph ) && px >= 0 && py >= 0 && px < pw && py < ph ) {
                    *result = (double)( ppix[(size_t) py * (size_t) pw + (size_t) px] & 0xFFFFFFU );
                }
                free( ppix );
            }
            break;
        }
        case GFXQ_LAYER:        *result = sdlscr_layer_enabled( gi( a[0], 0 ) ) ? -1.0 : 0.0; break;
        case GFXQ_PRIORITY:     *result = sdlscr_layer_getpriority( gi( a[0], 0 ) ); break;
        case GFXQ_PALETTE:      *result = (double) sdlscr_palette_get( gi( a[0], 0 ), gi( a[1], 0 ) ); break;
        case GFXQ_TARGET:       *result = sdlscr_gfx_target(); break;
        case GFXQ_TXTX:         sdlscr_text_getcursor( &x, &y ); *result = x; break;
        case GFXQ_TXTY:         sdlscr_text_getcursor( &x, &y ); *result = y; break;
        case GFXQ_TXTFG:        sdlscr_text_getcolors( &bg, &fg ); *result = fg; break;
        case GFXQ_TXTBG:        sdlscr_text_getcolors( &bg, &fg ); *result = bg; break;
        case GFXQ_TXTCHAR:      *result = sdlscr_text_getcell( gi( a[1], 0 ), gi( a[0], 0 ) ) & 0xFFU; break;
        case GFXQ_TXTFGAT:      *result = ( sdlscr_text_getcell( gi( a[1], 0 ), gi( a[0], 0 ) ) >> 8 ) & 0xFFU; break;
        case GFXQ_TXTBGAT:      *result = ( sdlscr_text_getcell( gi( a[1], 0 ), gi( a[0], 0 ) ) >> 16 ) & 0xFFU; break;
        case GFXQ_TXTGLYPH:     *result = sdlscr_text_glyph( gi( a[0], -1 ), gi( a[1], -1 ), false ); break;
        case GFXQ_TXTBUILTIN:   *result = sdlscr_text_glyph( gi( a[0], -1 ), gi( a[1], -1 ), true ); break;
        case GFXQ_TXTWIDTH:     sdlscr_text_getviewport( &x, &y, &w, &h ); *result = w; break;
        case GFXQ_TXTHEIGHT:    sdlscr_text_getviewport( &x, &y, &w, &h ); *result = h; break;
        case GFXQ_TILECELL:     *result = sdlscr_tile_getcell( gi( a[0], 0 ), gi( a[1], 0 ) ); break;
        case GFXQ_SPRX:         sdlscr_sprite_getpos( gi( a[0], 0 ), &x, &y ); *result = x; break;
        case GFXQ_SPRY:         sdlscr_sprite_getpos( gi( a[0], 0 ), &x, &y ); *result = y; break;
        case GFXQ_SPRIMAGE:     *result = sdlscr_sprite_getimage( gi( a[0], 0 ) ); break;
        case GFXQ_SPRON:        *result = sdlscr_sprite_active( gi( a[0], 0 ) ) ? -1.0 : 0.0; break;
        case GFXQ_SPRHITS:      *result = (double) sdlscr_sprite_hits( gi( a[0], 0 ) ); break;
        case GFXQ_SPRCOLLIDE:   *result = sdlscr_sprite_collide( gi( a[0], 0 ) ); break;
        case GFXQ_SPRCOLS:      sdlscr_sprite_getsize( gi( a[0], 0 ), &x, &y ); *result = x; break;
        case GFXQ_SPRROWS:      sdlscr_sprite_getsize( gi( a[0], 0 ), &x, &y ); *result = y; break;
        case GFXQ_SPRPATH:      *result = sdlscr_sprite_pathrunning( gi( a[0], 0 ) ) ? -1.0 : 0.0; break;
        case GFXQ_SPREVENT:     *result = sdlscr_sprite_pathevent(); break;
        case GFXQ_SPREVENTSPR:  *result = sdlscr_sprite_pathevent_sprite(); break;
        case GFXQ_SPREVENTS:    *result = (double) sdlscr_sprite_pathevents(); break;
        case GFXQ_SPRMOVING:    *result = sdlscr_sprite_moving( gi( a[0], 0 ) ) ? -1.0 : 0.0; break;
        case GFXQ_MOUSEX:       *result = sdlscr_mouse_get( MOUSEV_X ); break;
        case GFXQ_MOUSEY:       *result = sdlscr_mouse_get( MOUSEV_Y ); break;
        case GFXQ_MOUSEB:       *result = sdlscr_mouse_get( MOUSEV_BUTTONS ); break;
        case GFXQ_MOUSEPRESSED: *result = sdlscr_mouse_get( MOUSEV_PRESSED ); break;
        case GFXQ_MOUSERELEASED: *result = sdlscr_mouse_get( MOUSEV_RELEASED ); break;
        case GFXQ_MOUSEWHEEL:   *result = sdlscr_mouse_get( MOUSEV_WHEEL ); break;
        case GFXQ_MOUSESHAPE:   *result = sdlscr_mouse_get( MOUSEV_SHAPE ); break;
        case GFXQ_MOUSEEVENT:   *result = sdlscr_mouse_get( MOUSEV_EVENTS ); break;
        case GFXQ_MOUSEVISIBLE: *result = sdlscr_mouse_get( MOUSEV_VISIBLE ) ? -1.0 : 0.0; break;
        case GFXQ_EVENT:        *result = sdlscr_sprite_nextevent(); break;
        case GFXQ_UIEVENT: case GFXQ_UIKIND: case GFXQ_UIVALUE: case GFXQ_UIGET: case GFXQ_UICOUNT: case GFXQ_UIFOCUS: case GFXQ_UIOPEN: case GFXQ_UIEVENTS: case GFXQ_UIPIXEL:
        case GFXQ_UICARET: case GFXQ_UILINE: case GFXQ_UICOLUMN: case GFXQ_UISELECTED: case GFXQ_UILINES:
        case GFXQ_UITHEME: case GFXQ_UISYNTAX: case GFXQ_UICOLOR: case GFXQ_UISYNTAXCOLOR:
            return host_ui_query( q, a, result );
        default:                return false;
    }
    return true;
}

static const vm_gfx_t host_gfx = { host_gfx_op, host_gfx_query };

static const vm_sound_t host_sound = {
    host_snd_tone, host_snd_setwave, host_snd_setenv, host_snd_setvib, host_snd_settrem, host_snd_setpitch, host_snd_setvolume,
    host_snd_setbpm, host_snd_getbpm, host_snd_sync, host_snd_silence, host_snd_busy, host_snd_setinst, host_snd_setcut, host_snd_chord, host_snd_setpan
};

// the line editor of EDIT: ENTER returns the edited line, ESC (or a closed window) returns 0
static char* host_edit( struct _repl_t* r, const char* text ) {
    char buf[2048];         // more than the 80x25 screen holds
    if ( strlen( text ) >= sizeof(buf) ) {
        host_report( r, "? Line too long to edit" );
        return 0;
    }
    strcpy( buf, text );
    host_newline();
    int status = sdlscr_lineedit( buf, sizeof(buf), vblank_handler, &usrdata );
    if ( status == SDLSCR_EDIT_TOOLONG ) {
        host_report( r, "? Line too long to edit" );
        return 0;
    }
    return status == SDLSCR_EDIT_ACCEPTED ? strdup( buf ) : 0;
}

// FILES: a screenful was listed; any key goes on, Q or ESC stops
static bool host_pause( struct _repl_t* r ) {
    static const char msg[] = "-- more: any key continues, Q stops --";
    host_newline();
    int x = 0, y = 0;
    sdlscr_gettextcursor( &x, &y );
    sdlscr_puts( msg );
    int key = sdlscr_getkey();
    sdlscr_locate( 0, y );
    sdlscr_printf( -1, -1, -1, -1, "%*s", (int) sizeof(msg) - 1, "" );
    sdlscr_locate( 0, y );
    return key != -1 && key != 'q' && key != 'Q';
}

static void host_edit_window( void );
static int host_policy_ask( void* ud, int category, const char* what );

// TOOL (basrepl.c): the tool owns the screen while it runs; what the caller had on the text screen (contents, cursor, colors) comes back afterwards, and what
// the tool may have left (a UI form, graphics, sprites) is cleaned up. A caller with a UI open finds it closed.
#define HOST_TOOL_DEPTH 8

static struct { uint8_t* text; size_t len; int cx, cy, bg, fg; } host_tool_saved[ HOST_TOOL_DEPTH ];
static int host_tool_level = 0;

static void host_toolbegin( repl_t* outer ) {
    (void) outer;
    if ( host_tool_level >= HOST_TOOL_DEPTH ) {
        ++host_tool_level;
        return;
    }
    __typeof__( host_tool_saved[0] )* s = &host_tool_saved[ host_tool_level++ ];
    size_t need = sdlscr_text_save( 0, 0 );
    s->text = (uint8_t*) malloc( need );
    s->len = s->text != 0 ? sdlscr_text_save( s->text, need ) : 0U;
    sdlscr_text_getcursor( &s->cx, &s->cy );
    sdlscr_text_getcolors( &s->bg, &s->fg );
}

static void host_toolend( repl_t* outer ) {
    (void) outer;
    host_ui_shutdown();                 // the graphics (sprites, tiles, palettes, layers) are left alone: they are the caller's
    if ( --host_tool_level >= HOST_TOOL_DEPTH ) {
        return;
    }
    __typeof__( host_tool_saved[0] )* s = &host_tool_saved[ host_tool_level ];
    if ( s->text != 0 ) {
        sdlscr_text_restore( s->text, s->len );
        free( s->text );
        s->text = 0;
    }
    sdlscr_text_setcolors( s->bg, s->fg );
    sdlscr_locate( s->cx, s->cy );
}

static void init_host( void ) {
    policy_enable( true );                      // what a running program may do: policy.h
    policy_set_asker( host_policy_ask, 0 );
    if ( !init_repl( &repl ) ) {
        fprintf( stderr, "failed to initialize the BASIC system\n" );
        exit( EXIT_FAILURE );
    }
    repl.report    = host_report;
    repl.print     = host_print;
    repl.printn    = host_printn;
    repl.inkey     = host_inkey;
    repl.breakesc  = host_breakesc;
    repl.keydown   = host_keydown;
    repl.clipget   = host_clipget;
    repl.clipset   = host_clipset;
    repl.input     = host_input;
    repl.getkey    = host_getkey;
    repl.interrupt = host_interrupt;
    repl.save      = host_save;
    repl.sound     = &host_sound;
    repl.gfx       = &host_gfx;
    repl.hlstyle   = ansi_hlstyle;
    repl.edit      = host_edit;
    int width = 0, height = 0;
    sdlscr_gettextscreensize( &width, &height );
    repl.pagesize  = height > 2 ? height - 1 : 0;       // one line stays for the prompt of the pause
    repl.pause     = host_pause;
    repl.toolsok   = true;                     // TOOL: runs the editors of the tools folder
    repl.toolbegin = host_toolbegin;
    repl.toolend   = host_toolend;
}


#define PAGER_TEXT_COLOR    22
#define PAGER_QUERY_COLOR   51

static void pager( const char *text ) {
    int width = 0, height = 0;
    sdlscr_gettextscreensize( &width, &height );
    const char* s = text; int lines = 1;
    while ( *s != '\0' ) {
        if ( *s == '\n' ) ++lines;
        ++s;
    }
    int screenful = height - 1;
    s = text;
    lines = 0; const char* s0 = s;
    for (;;) {
        if ( *s == '\n' || *s == '\0' ) {
            if ( *s == '\n' ) {
                ++s;
            }
            if ( ++lines >= screenful || *s == '\0' ) {
                lines = 0;
                static char tmp[2048U];
                size_t len = s - s0;
                if ( len > 2047U ) len = 2047U;
                if ( len ) {
                    memcpy( tmp, s0, len );
                }
                tmp[len] = '\0';
                int cursX = 0, cursY = 0;
                sdlscr_printf( -1, -1, -1, PAGER_TEXT_COLOR, "%s", tmp );
                for (;;) {
                    if ( *s == '\0' ) break;
                    sdlscr_gettextcursor( &cursX, &cursY );
                    sdlscr_printf( -1, -1, -1, PAGER_QUERY_COLOR, "%s", "Press ENTER to continue, Q + ENTER to quit: " );
                    tmp[0] = '\0';
                    int ev = sdlscr_lineinput( 0, tmp, 16U, vblank_handler, &usrdata );
                    if ( ev & SDLEV_SCREENWORKERFINISHED ) {
                        longjmp( exit_jump, 1 );
                    }
                    if ( tmp[0] == '\0' ) break;
                    ucase_buf( tmp );
                    if ( strcmp( tmp, "Q" ) == 0 ) {
                        longjmp( ready_jump, 1 );
                    }
                }
                if ( *s == '\0' ) {
                    break;
                }
                sdlscr_locate( 0, cursY - 1 );
                sdlscr_printf( -1, -1, -1, -1, "%s", "                                            " );
                sdlscr_locate( 0, cursY - 1 );
                s0 = s;
            }
        } else {
            ++s;
        }
    }
    longjmp( ready_jump, 1 );
}

// returns false if the line was empty or a program line (no "Ready." after it)
static bool handle_input( const char* buf ) {
    const char* p = buf;
    while ( *p == ' ' || *p == '\t' ) {
        ++p;
    }
    if ( *p == '\0' ) {
        return false;
    }
    char* ucase = strdup( buf );
    if ( ucase != 0 ) {
        ucase_buf( ucase );
        if ( strcmp( ucase, "SHOW WARRANTY" ) == 0 ) {
            free( ucase );
            pager( warranty );
            // does not return
        }
        if ( strcmp( ucase, "SHOW COPYING" ) == 0 ) {
            free( ucase );
            pager( copying );
            // does not return
        }
        free( ucase );
    }
    // everything else is BASIC: a numbered line is stored, anything else is run now
    bool stored = *p >= '0' && *p <= '9';   // entering or deleting a program line: no "Ready." (keeps the editing flow)
    sdlscr_pollkeys( true );
    repl_enter( &repl, buf );
    sdlscr_pollkeys( false );
    host_ui_shutdown();         // a program that stopped (END, an error, Break) leaves no UI on the graphics layer: it would hide the prompt
    if ( repl.fulledit ) {      // EDIT without a target (not run from inside the REPL: the editor enters lines itself)
        repl.fulledit = false;
        const char* ed = getenv( "ENGINE1999_EDITOR" );
        bool window = repl.editwin || ( ed != 0 && strcmp( ed, "window" ) == 0 );     // EDIT WINDOW, or the setting that makes it the default
        repl.editwin = false;
        if ( window ) {
            host_edit_window();
        } else {
            fulledit_run( &repl, sdlscr_driver( vblank_handler, &usrdata ) );
        }
    }
    if ( repl.monitor ) {       // MONITOR: same, the monitor runs REPL functions itself
        repl.monitor = false;
        monitor_run( &repl, sdlscr_driver( vblank_handler, &usrdata ) );
    }
    return !stored;
}

// -- the security policy: the question of the window (policy.h, docs/security-policy.md) ----------------------------------

// The running program wants a power it does not have. A modal dialog on the UI layer asks "Allow / Deny", and after an Allow for how long (this session,
// 24 hours, always). If the program has no UI open, the UI is opened for the question and the graphics layer is put back afterwards.
#define PD_PANEL    9900
static int host_policy_ask( void* ud, int category, const char* what ) {
    (void) ud;
    bool wasopen = host_ui_open;
    uint8_t* saved = 0;
    size_t savedlen = 0;
    bool layerwas = sdlscr_layer_enabled( UI_LAYER );
    uint32_t pal[ UI_PAL_COLORS + UI_SYN_COLORS ];                          // (the theme AND the syntax colors: host_ui_start() sets all 32 entries 224 .. 255)
    int themewas = host_ui_theme;
    int answer = POL_ANS_DENY;
    if ( !wasopen ) {
        size_t need = sdlscr_gfx_grab( UI_LAYER, 0, 0, 639, 299, 0, 0 );
        saved = (uint8_t*) malloc( need );
        if ( saved != 0 ) {
            savedlen = sdlscr_gfx_grab( UI_LAYER, 0, 0, 639, 299, saved, need );
        }
        for ( int i = 0; i < UI_PAL_COLORS + UI_SYN_COLORS; ++i ) {
            pal[i] = sdlscr_palette_get( UI_LAYER, UI_PALBASE + i );
        }
        host_ui_start();
    }
    char l1[72], l2[72], title[64];
    size_t wl = strlen( what );
    snprintf( l1, sizeof(l1), "%.58s", what );
    l2[0] = '\0';
    if ( wl > 58U ) {
        snprintf( l2, sizeof(l2), "%.55s%s", what + 58, wl > 113U ? "..." : "" );
    }
    snprintf( title, sizeof(title), "Permission: %s", policy_category_name( category ) );
    ui_add( &host_ui, UIK_PANEL, PD_PANEL, 60, 70, 520, 150, title, 0 );
    ui_add( &host_ui, UIK_LABEL, PD_PANEL + 1, 76, 100, 488, 14, "The running program wants to:", 0 );
    ui_add( &host_ui, UIK_LABEL, PD_PANEL + 2, 76, 118, 488, 14, l1, 0 );
    ui_add( &host_ui, UIK_LABEL, PD_PANEL + 3, 76, 134, 488, 14, l2, 0 );
    ui_add( &host_ui, UIK_LABEL, PD_PANEL + 4, 76, 154, 488, 14, "Allow it?", 0 );
    ui_add( &host_ui, UIK_BUTTON, PD_PANEL + 10, 100, 184, 140, 24, "Allow", 0 );
    ui_add( &host_ui, UIK_BUTTON, PD_PANEL + 11, 400, 184, 140, 24, "Deny", 0 );
    ui_add( &host_ui, UIK_BUTTON, PD_PANEL + 12, 76, 184, 110, 24, "This session", 0 );
    ui_add( &host_ui, UIK_BUTTON, PD_PANEL + 13, 196, 184, 110, 24, "24 hours", 0 );
    ui_add( &host_ui, UIK_BUTTON, PD_PANEL + 14, 316, 184, 110, 24, "Always", 0 );
    ui_add( &host_ui, UIK_BUTTON, PD_PANEL + 15, 436, 184, 110, 24, "Cancel", 0 );
    for ( int id = PD_PANEL + 12; id <= PD_PANEL + 15; ++id ) {
        ui_set_visible( &host_ui, id, false );
    }
    ui_set_modal( &host_ui, PD_PANEL );
    ui_set_focus( &host_ui, PD_PANEL + 11 );
    bool done = false, stage2 = false;
    while ( !done && !sdlscr_term() && !sdlscr_breakrequested() ) {
        sdlscr_vsync();
        host_ui_step();
        ui_event_t ev;
        while ( !done && ui_next_event( &host_ui, &ev ) ) {
            if ( ev.id == PD_PANEL && ev.kind == UIE_CANCEL ) {
                done = true;
            } else if ( ev.kind == UIE_CLICK ) {
                if ( ev.id == PD_PANEL + 10 && !stage2 ) {
                    stage2 = true;
                    ui_set_visible( &host_ui, PD_PANEL + 10, false );
                    ui_set_visible( &host_ui, PD_PANEL + 11, false );
                    for ( int id = PD_PANEL + 12; id <= PD_PANEL + 15; ++id ) {
                        ui_set_visible( &host_ui, id, true );
                    }
                    ui_set_text( &host_ui, PD_PANEL + 4, "For how long?" );
                    ui_set_focus( &host_ui, PD_PANEL + 12 );
                } else if ( ev.id == PD_PANEL + 11 || ev.id == PD_PANEL + 15 ) {
                    done = true;
                } else if ( ev.id == PD_PANEL + 12 ) {
                    answer = POL_ANS_SESSION; done = true;
                } else if ( ev.id == PD_PANEL + 13 ) {
                    answer = POL_ANS_DAY; done = true;
                } else if ( ev.id == PD_PANEL + 14 ) {
                    answer = POL_ANS_ALWAYS; done = true;
                }
            }
        }
    }
    ui_set_modal( &host_ui, 0 );
    for ( int id = PD_PANEL + 15; id >= PD_PANEL; --id ) {
        ui_remove( &host_ui, id );
    }
    if ( wasopen ) {
        ui_draw( &host_ui, true );
    } else {
        host_ui_shutdown();
        for ( int i = 0; i < UI_PAL_COLORS + UI_SYN_COLORS; ++i ) {
            sdlscr_palette_set( UI_LAYER, UI_PALBASE + i, pal[i] );
        }
        if ( saved != 0 && savedlen > 0 ) {
            sdlscr_gfx_blit( UI_LAYER, saved, savedlen, 0, 0, false );
        }
        sdlscr_layer_enable( UI_LAYER, layerwas );
        host_ui_theme = themewas;
    }
    free( saved );
    return answer;
}


// -- the editor window: EDIT WINDOW (a UI widget on the graphics layer, docs/ui-subsystem.md "The multi-line text editor") ----------------------------------

// The stored program as text in a multi-line editor widget; OK enters the text as the program (NEW and every line like a typed one), Apply does it and stays,
// Cancel (and ESC) leaves without. It is the same editor as UI EDIT gives a BASIC program, so it has selection, the clipboard and undo.
#define EW_PANEL    9800

static void host_edit_window( void ) {
    size_t len = 0;
    char* orig = repl_program_text( &repl, &len );
    if ( orig == 0 ) {
        return;
    }
    if ( len > (size_t) UI_EDITMAX ) {                  // (the widget would cut the text and OK would then replace the program by the cut one: never open it)
        free( orig );
        repl.report( &repl, "? The program is too long for the editor window: use EDIT\n" );
        return;
    }
    uint8_t* saved = 0;
    size_t savedlen = 0;
    bool layerwas = sdlscr_layer_enabled( UI_LAYER );
    uint32_t pal[ UI_PAL_COLORS + UI_SYN_COLORS ];
    size_t need = sdlscr_gfx_grab( UI_LAYER, 0, 0, 639, 299, 0, 0 );
    saved = (uint8_t*) malloc( need );
    if ( saved != 0 ) {
        savedlen = sdlscr_gfx_grab( UI_LAYER, 0, 0, 639, 299, saved, need );
    }
    for ( int i = 0; i < UI_PAL_COLORS + UI_SYN_COLORS; ++i ) {
        pal[i] = sdlscr_palette_get( UI_LAYER, UI_PALBASE + i );
    }
    host_ui_start();
    {                                                   // ENGINE1999_UITHEME=0|1|2|classic|dark|contrast: the colors of this window (the classic theme is the default)
        const char* th = getenv( "ENGINE1999_UITHEME" );
        if ( th != 0 && th[0] != '\0' ) {
            int n = th[0] >= '0' && th[0] <= '9' ? atoi( th ) : strcmp( th, "dark" ) == 0 ? 1 : strcmp( th, "contrast" ) == 0 ? 2 : 0;
            host_ui_set_theme( n );
        }
    }
    const scrdrv_t* drv = sdlscr_driver( vblank_handler, &usrdata );
    int keystate = drv->begin();
    ui_add( &host_ui, UIK_PANEL, EW_PANEL, 0, 0, 640, 300, "Program editor", 0 );
    ui_add( &host_ui, UIK_EDIT, EW_PANEL + 1, 6, 24, 628, 242, orig, 0 );
    ui_add( &host_ui, UIK_BUTTON, EW_PANEL + 2, 6, 272, 70, 22, "OK", 0 );
    ui_add( &host_ui, UIK_BUTTON, EW_PANEL + 3, 82, 272, 70, 22, "Apply", 0 );
    ui_add( &host_ui, UIK_BUTTON, EW_PANEL + 4, 158, 272, 70, 22, "Cancel", 0 );
    ui_add( &host_ui, UIK_LABEL, EW_PANEL + 5, 238, 277, 396, 14, "Ctrl+C / X / V / Z / Y, Shift+arrows select. Tab: buttons.", 0 );
    ui_set_syntax( &host_ui, EW_PANEL + 1, 1 );           // the colors of LIST
    ui_draw( &host_ui, true );
    ui_set_modal( &host_ui, EW_PANEL );
    ui_set_focus( &host_ui, EW_PANEL + 1 );
    bool done = false, escwarn = false;
    while ( !done && !sdlscr_term() ) {
        sdlscr_vsync();
        host_ui_step();
        ui_event_t ev;
        while ( !done && ui_next_event( &host_ui, &ev ) ) {
            char msg[200];
            size_t count = 0;
            bool apply = false;
            if ( ev.id == EW_PANEL + 1 && ev.kind == UIE_CHANGE ) {
                escwarn = false;
            } else if ( ev.id == EW_PANEL && ev.kind == UIE_CANCEL ) {
                const char* now = ui_get_text( &host_ui, EW_PANEL + 1 );
                if ( now == 0 || strcmp( now, orig ) == 0 || escwarn ) {
                    done = true;
                } else {
                    escwarn = true;
                    ui_set_text( &host_ui, EW_PANEL + 5, "Not applied: ESC again (or Cancel) discards, OK applies." );
                }
            } else if ( ev.kind == UIE_CLICK && ev.id == EW_PANEL + 4 ) {
                done = true;
            } else if ( ev.kind == UIE_CLICK && ( ev.id == EW_PANEL + 2 || ev.id == EW_PANEL + 3 ) ) {
                apply = true;
            }
            if ( apply ) {
                if ( !repl_apply_text( &repl, ui_get_text( &host_ui, EW_PANEL + 1 ), msg, sizeof(msg), &count ) ) {
                    ui_set_text( &host_ui, EW_PANEL + 5, msg );
                } else if ( msg[0] != '\0' ) {
                    ui_set_text( &host_ui, EW_PANEL + 5, msg );
                } else {
                    char ok[64];
                    snprintf( ok, sizeof(ok), "Applied: %u line%s.", (unsigned) count, count == 1U ? "" : "s" );
                    ui_set_text( &host_ui, EW_PANEL + 5, ok );
                    free( orig );
                    orig = strdup( ui_get_text( &host_ui, EW_PANEL + 1 ) );
                    if ( orig == 0 ) {
                        orig = strdup( "" );
                    }
                    if ( ev.id == EW_PANEL + 2 ) {
                        done = true;
                    }
                }
            }
        }
    }
    drv->end( keystate );
    ui_set_modal( &host_ui, 0 );
    host_ui_shutdown();
    for ( int i = 0; i < UI_PAL_COLORS + UI_SYN_COLORS; ++i ) {
        sdlscr_palette_set( UI_LAYER, UI_PALBASE + i, pal[i] );
    }
    if ( saved != 0 && savedlen > 0 ) {
        sdlscr_gfx_blit( UI_LAYER, saved, savedlen, 0, 0, false );
    }
    sdlscr_layer_enable( UI_LAYER, layerwas );
    free( saved );
    free( orig );
}

// -- command line ----------------------------------------------------------------------

static void usage( FILE* out, const char* prog ) {
    fprintf( out, "Usage: %s [options]\n\nDebug output (to standard output, off by default):\n", prog );
    basdbg_usage( out );
    fprintf( out, "\nSecurity (what a running program may do; see the manual):\n  %-20s %s\n  %-20s %s\n", "--allow=list", "let programs use these powers without asking: read, write (outside their folder), shell, net, or all",
        "--deny=list", "refuse these powers without asking (the same words)" );
    fprintf( out, "\nTesting:\n  %-20s %s\n  %-20s %s\n  %-20s %s\n  %-20s %s\n", "--fixedstep[=hz]", "time is the screen frames (60 a second by default), advanced only when the program waits: reproducible runs, with --script", "--headless", "run without an X server or a visible window (SDL's offscreen video driver; screenshots and --script still work)", "--record=file", "write the keys, text and mouse events of the window to a script, with their frame numbers (replay it with --script)", "--script=file", "feed a script of timed keys, text, mouse moves, waits and screenshots to the window (see the manual)" );
    fprintf( out, "\nArrays:\n  %-20s %s\n", "--no-autoexpand", "a write beyond the end of a DIM a(DYNAMIC) array is an error, it does not grow (also ENGINE1999_NOAUTOEXPAND=1)" );
    fprintf( out, "\nOther:\n  %-20s %s\n  %-20s %s\n", "--version", "show the version", "-h, --help", "show this text" );
}

// returns false if the command line is invalid or help was requested (the reason has been printed)
static bool parse_args( int argc, char** argv, bool* phelp ) {
    for ( int i=1; i < argc; ++i ) {
        const char* arg = argv[i];
        if ( strcmp( arg, "-h" ) == 0 || strcmp( arg, "--help" ) == 0 ) {
            *phelp = true;
            return false;
        }
        if ( strcmp( arg, "--version" ) == 0 ) {
            printf( "Engine 1999 %s\n", ENGINE_VERSION );
            exit( EXIT_SUCCESS );
        }
        if ( strncmp( arg, "--allow=", 8U ) == 0 || strncmp( arg, "--deny=", 7U ) == 0 ) {
            bool allow = arg[2] == 'a';
            char err[100];
            if ( !policy_set_option( arg + ( allow ? 8 : 7 ), allow, err, sizeof(err) ) ) {
                fprintf( stderr, "%s: %s\n", argv[0], err );
                return false;
            }
            continue;
        }
        if ( strcmp( arg, "--fixedstep" ) == 0 || strncmp( arg, "--fixedstep=", 12U ) == 0 ) {      // (fixclock.h; not for built executables, like --script)
            int hz = 60;
            if ( arg[11] == '=' ) {
                char* e = 0;
                long v = strtol( arg + 12, &e, 10 );
                if ( e == arg + 12 || *e != '\0' || v < 1 || v > 1000 ) {
                    fprintf( stderr, "%s: --fixedstep=HZ takes 1 .. 1000\n", argv[0] );
                    return false;
                }
                hz = (int) v;
            }
            fixclock_enable( hz );
            continue;
        }
        if ( strcmp( arg, "--no-autoexpand" ) == 0 ) {
            vmem_set_autoexpand( false );
            continue;
        }
        if ( strcmp( arg, "--headless" ) == 0 ) {       // no X server needed: SDL's offscreen video driver (a SDL_VIDEODRIVER of the environment wins)
            setenv( "SDL_VIDEODRIVER", "offscreen", 0 );
            continue;
        }
        if ( strncmp( arg, "--record=", 9U ) == 0 ) {        // (the input events as a script, sdlscript.h; not for built executables, like --script)
            char err[1200];
            if ( arg[9] == '\0' || !sdlscript_record_open( arg + 9, err, sizeof(err) ) ) {
                fprintf( stderr, "%s: --record: %s\n", argv[0], arg[9] == '\0' ? "a file name is needed" : err );
                exit( 2 );
            }
            atexit( sdlscript_record_close );
            continue;
        }
        if ( strncmp( arg, "--script=", 9U ) == 0 ) {        // (scripted input, sdlscript.h; not for built executables: run_embedded() has no such option)
            char err[1200];
            if ( !sdlscript_load( arg + 9, err, sizeof(err) ) ) {
                fprintf( stderr, "%s: script: %s\n", argv[0], err );
                exit( 2 );
            }
            continue;
        }
        bool found = basdbg_option( arg );
        if ( !found ) {
            fprintf( stderr, "%s: unknown option '%s'\n", argv[0], arg );
            return false;
        }
    }
    return true;
}

// -- built executables (the BUILD statement, basbuild.c) -----------------------------------------
//
// BUILD links this object file with the program, which ld -r -b binary turns into an object that defines the symbols below. In
// the engine itself they are not defined (weak: their address is 0) and main() starts the REPL.

extern const unsigned char embedded_program_start[] __asm__( "_binary_program_e99_start" ) __attribute__((weak));
extern const unsigned char embedded_program_end[] __asm__( "_binary_program_e99_end" ) __attribute__((weak));

// the longest line of the prompt (and of AUTO): 4095 characters; a window screen of 80 x 25 holds fewer (the editor leaves a row free), so the practical
// limit there is 1919; the console host has the same limit (CON_PROMPTMAX), and a redirected input has the full 4095
#define PROMPT_BUFSIZE  4096U

#define TITLECOLOR  3
#define INFOCOLOR   6

static const char about_text[] =
    "Engine 1999 " ENGINE_VERSION " (c) Copyright 2026 Ekkehard Morgenstern.\n"
    "\n"
    "This program contains the runtime of Engine 1999, free software that is licensed under the GNU General\n"
    "Public License, version 3 or later, with the Engine1999 Runtime Exception (file LICENSE-EXCEPTION of\n"
    "Engine 1999). The program that it runs is not covered by that license; it has its own terms.\n"
    "\n"
    "In short, the exception allows this executable to be distributed under terms of the author's choice if:\n"
    "  - the runtime in it is the unmodified runtime of Engine 1999 (if Engine 1999 code was modified, the GPL\n"
    "    applies to the whole executable),\n"
    "  - this notice stays in the executable and keeps showing with --engine1999-about,\n"
    "  - the runtime itself stays under the GPL: parts taken out of the executable, or the Engine on its own,\n"
    "    may not be conveyed under other terms.\n"
    "SDL2 (zlib license) and the C library (LGPL) are linked dynamically and keep their own licenses.\n"
    "\n"
    "The runtime comes with ABSOLUTELY NO WARRANTY.\n"
    "Contact: ekkehard@ekkehardmorgenstern.de\n";

// runs the embedded program and ends: no banner, no REPL. A program that ends normally is left at once (after its sound has
// finished, but 10 s at most); one that ends with an error keeps the screen until a key is pressed.
static int run_embedded( int argc, char** argv ) {
    if ( argc > 1 && strcmp( argv[1], "--engine1999-about" ) == 0 ) {      // the only option the runtime takes; the rest is for the program
        fputs( about_text, stdout );
        return EXIT_SUCCESS;
    }
    // the switches of the runtime come first and are not the program's: --engine1999-allow=LIST, --engine1999-deny=LIST
    int shift = 0;
    for ( ; argc > 1 + shift; ++shift ) {
        const char* a = argv[ 1 + shift ];
        if ( strncmp( a, "--engine1999-allow=", 19U ) == 0 || strncmp( a, "--engine1999-deny=", 18U ) == 0 ) {
            bool allow = a[13] == 'a';
            char err[100];
            if ( !policy_set_option( a + ( allow ? 19 : 18 ), allow, err, sizeof(err) ) ) {
                fprintf( stderr, "%s: %s\n", argv[0], err );
                return 2;
            }
        } else {
            break;
        }
    }
    if ( shift > 0 ) {
        argv[shift] = argv[0];
        argv += shift;
        argc -= shift;
    }
    sdl_init();
    srand( time(0) );
    init_usrdata( &usrdata );
    init_host();
    repl.argc = argc;                       // ARGC, ARG$(n): argv[0] is the executable
    repl.argv = (const char* const*) argv;
    static char selfexe[4096], selfdir[4096];
    ssize_t selflen = readlink( "/proc/self/exe", selfexe, sizeof(selfexe) - 1U );
    if ( selflen > 0 ) {                    // the security policy: the program is this executable, its folder is the executable's folder
        selfexe[selflen] = '\0';
        snprintf( selfdir, sizeof(selfdir), "%s", selfexe );
        char* sl = strrchr( selfdir, '/' );
        if ( sl != 0 ) { if ( sl == selfdir ) selfdir[1] = '\0'; else *sl = '\0'; }
        repl.policyfile = selfexe;
        repl.policyimage = embedded_program_start;
        repl.policyimagelen = (size_t)( embedded_program_end - embedded_program_start );
        repl.policyroot = selfdir;
    }
    bool ok = repl_load_image( &repl, embedded_program_start, (size_t)( embedded_program_end - embedded_program_start ) );
    if ( ok ) {
        sdlscr_pollkeys( true );
        ok = repl_run( &repl );
        sdlscr_pollkeys( false );
    }
    if ( repl.quit ) {      // BYE [code]: the program ends the process at once, with its code
        int code = repl.exitcode;
        cleanup_repl( &repl );
        return code;
    }
    if ( !sdlscr_term() ) {
        if ( !ok && !break_reported ) {
            host_newline();
            sdlscr_printf( -1, -1, -1, INFOCOLOR, "%s", "Press any key to end the program." );
            sdlscr_getkey();
        } else if ( ok ) {
            for ( int waited = 0; waited < 500 && !sdlscr_term() && sdlscr_pollkey() == 0; ++waited ) {
                bool busy = false;
                for ( int ch = 0; ch < 8; ++ch ) {
                    busy = busy || sdlaud_busy( ch );
                }
                if ( !busy ) {
                    break;
                }
                sdlutil_nanosleep( 20000000ULL, 0 );
            }
        }
    }
    cleanup_repl( &repl );
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}

static int host_main( int argc, char** argv );
int main( int argc, char** argv ) {
    return assertlog_status( host_main( argc, argv ) );      // ASSERT failures make exit status 0 into 4 (assertlog.h)
}

static int host_main( int argc, char** argv ) {
    atexit( av_shutdown );                  // the AV thread (av.h) writes what is queued and closes open captures at the end

    if ( embedded_program_start != 0 ) {
        return run_embedded( argc, argv );
    }

    bool help = false;
    if ( !parse_args( argc, argv, &help ) ) {
        usage( help ? stdout : stderr, argv[0] );
        return help ? EXIT_SUCCESS : 2;
    }

    sdlscr_setkeydebug( basdbg_on( BASDBG_KEYS ) );
    sdlscr_setframedebug( basdbg_on( BASDBG_FRAMES ) );
    sdl_init();
    sdlscript_record_start();
    sdlscript_start();                      // (--script=file: a thread that pushes the events; nothing without the option)

    srand( time(0) );

    init_usrdata( &usrdata );
    init_host();

    sdlscr_printf( -1, -1, -1, TITLECOLOR, "%s",
        "Engine 1999 " ENGINE_VERSION " (c) Copyright 2026 Ekkehard Morgenstern.\n"
    );
    sdlscr_printf( -1, -1, -1, INFOCOLOR, "%s",
        "This program comes with ABSOLUTELY NO WARRANTY; for details type 'SHOW WARRANTY'"
        "This is free software, and you are welcome to redistribute it under certain con-ditions; "
        "type 'SHOW COPYING' for details.\n"
        "Programs written in Engine 1999, and executables made from them with BUILD, are covered by the\n"
        "Engine1999 Runtime Exception; type 'SHOW COPYING' for details.\n"
        "\n"
    );

    volatile int v = setjmp( exit_jump );
    if ( v != 0 ) goto EXIT;

    for (;;) {  // READY loop
        // uint64_t last = sdlscr_getnsec(0);

        setjmp( ready_jump );
        host_newline();
        sdlscr_printf( -1, -1, -1, -1, "%s", "Ready.\n" );

        while ( !sdlscr_term() ) {
            char buf[PROMPT_BUFSIZE + 16]; buf[0] = '\0';
            if ( repl.autoline != LINENO_NONE ) {
                // AUTO: the host prompts with the next line number; an empty line ends it
                if ( repl.autoline > LINENO_MAX ) {
                    repl.autoline = LINENO_NONE;
                    host_newline();
                    sdlscr_printf( -1, -1, -1, -1, "%s", "Ready.\n" );
                    continue;
                }
                char text[PROMPT_BUFSIZE]; text[0] = '\0';
                sdlscr_printf( -1, -1, -1, -1, "%u ", (unsigned) repl.autoline );
                int aev = sdlscr_lineinput( 0, text, sizeof(text), vblank_handler, &usrdata );
                if ( aev & SDLEV_SCREENWORKERFINISHED ) break;
                const char* t = text;
                while ( *t == ' ' || *t == '\t' ) {
                    ++t;
                }
                if ( *t == '\0' ) {
                    repl.autoline = LINENO_NONE;
                    host_newline();
                    sdlscr_printf( -1, -1, -1, -1, "%s", "Ready.\n" );
                    continue;
                }
                snprintf( buf, sizeof(buf), "%u %s", (unsigned) repl.autoline, t );
                uint32_t entered = repl.autoline;
                handle_input( buf );
                if ( repl.quit ) break;
                if ( repl.autoline == entered ) {       // (the line may have been an AUTO of its own)
                    repl.autoline += repl.autostep;
                }
                continue;
            }
            int ev = sdlscr_screeninput( buf, PROMPT_BUFSIZE, vblank_handler, &usrdata );
            if ( ev & SDLEV_SCREENWORKERFINISHED ) break;
            bool ready = handle_input( buf );
            if ( repl.quit ) break;         // BYE / EXIT
            if ( ready ) {
                host_newline();
                sdlscr_printf( -1, -1, -1, -1, "%s", "Ready.\n" );
            }
        }

        break;
    }

EXIT:
    {
        int code = repl.quit ? repl.exitcode : EXIT_SUCCESS;     // BYE [code]
        cleanup_repl( &repl );
        return code;
    }
}
